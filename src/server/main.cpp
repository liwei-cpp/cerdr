#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <exception>
#include <string>
#include <vector>

#include "common/language.h"
#include "common/launch.h"
#include "common/paths.h"
#include "common/say.h"
#include "server/job.h"
#include "server/server.h"

namespace {

using cerdr::say;

std::string usage() {
    return say(
        "用法：cerdr-server [选项]\n"
        "  --dir <目录>           运行目录，默认为系统的用户运行目录\n"
        "  --daemon               在后台运行\n"
        "  --stdio                通过标准输入输出连接本机的 server，供 SSH 使用\n"
        "  --job <JSON>           运行 git 等很慢的工作，由后台程序自己使用\n"
        "  --machine <名称>=<JSON> 添加一台机器，JSON 是连接命令的参数数组\n");
}

bool writeAll(int fd, const char* p, std::size_t n) {
    while (n > 0) {
        const ssize_t w = ::write(fd, p, n);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return false;
        p += w;
        n -= static_cast<std::size_t>(w);
    }
    return true;
}

// 只负责搬运数据。SSH 断开时它结束，真正的 server 和终端不受影响
int bridge(const std::string& dir) {
    const int sock = cerdr::connectOrStartServer(dir);
    pollfd fds[2] = {{0, POLLIN, 0}, {sock, POLLIN, 0}};
    char buf[65536];
    for (;;) {
        if (::poll(fds, 2, -1) < 0) {
            if (errno == EINTR) continue;
            return 1;
        }
        if (fds[0].revents) {
            const ssize_t n = ::read(0, buf, sizeof buf);
            if (n <= 0 || !writeAll(sock, buf, static_cast<std::size_t>(n))) return 0;
        }
        if (fds[1].revents) {
            const ssize_t n = ::read(sock, buf, sizeof buf);
            if (n <= 0 || !writeAll(1, buf, static_cast<std::size_t>(n))) return 0;
        }
    }
}

void daemonize(const std::string& dir) {
    if (::fork() > 0) ::_exit(0);
    ::setsid();
    if (::fork() > 0) ::_exit(0);
    [[maybe_unused]] int r = ::chdir("/");
    const int null = ::open("/dev/null", O_RDWR);
    const int log = ::open((dir + "/server.log").c_str(), O_WRONLY | O_CREAT | O_APPEND, 0600);
    ::dup2(null, 0);
    ::dup2(null, 1);
    ::dup2(log >= 0 ? log : null, 2);
}

}  // namespace

int main(int argc, char** argv) {
    ::signal(SIGPIPE, SIG_IGN);
    cerdr::setLanguage(cerdr::interfaceLanguage());
    std::string dir = cerdr::runtimeDir();
    std::vector<cerdr::MachineSpec> machines;
    bool background = false, stdio = false;
    try {
        for (int i = 1; i < argc; ++i) {
            const std::string a = argv[i];
            const bool more = i + 1 < argc;
            if (a == "--dir" && more) {
                dir = argv[++i];
            } else if (a == "--daemon") {
                background = true;
            } else if (a == "--stdio") {
                stdio = true;
            } else if (a == "--job" && more) {
                return cerdr::jobMain(argv[++i]);
            } else if (a == "--machine" && more) {
                const std::string s = argv[++i];
                const auto eq = s.find('=');
                const auto j = cerdr::Json::parse(eq == s.npos ? "" : s.substr(eq + 1), nullptr, false);
                if (eq == 0 || !j.is_array() || j.empty() || s.substr(0, eq) == "local")
                    throw std::runtime_error(cerdr::say("--machine 的格式不正确"));
                machines.push_back({s.substr(0, eq), j.get<std::vector<std::string>>()});
            } else {
                std::fputs(usage().c_str(), a == "--help" ? stdout : stderr);
                return a == "--help" ? 0 : 2;
            }
        }
        if (stdio) return bridge(dir);
        cerdr::ensurePrivateDir(dir);
        if (background) daemonize(dir);
        cerdr::Server server(dir, std::move(machines));
        if (!server.run()) {
            std::fprintf(stderr, "%s\n", cerdr::say("已有 cerdr-server 在使用 {}", dir).c_str());
            return background ? 0 : 1;
        }
        // 不做正常的清理：工作线程可能仍在等待没有响应的目录，等它们结束会使程序无法退出
        std::fflush(nullptr);
        ::_exit(0);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "cerdr-server: %s\n", e.what());
        return 1;
    }
}
