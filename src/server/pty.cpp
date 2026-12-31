#include "server/pty.h"

#include <fcntl.h>
#include <pty.h>
#include <pwd.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string_view>

#include "common/say.h"

extern char** environ;

namespace cerdr {

std::string userShell() {
    if (const char* s = std::getenv("SHELL"); s && *s) return s;
    if (const passwd* pw = ::getpwuid(::getuid()); pw && pw->pw_shell && *pw->pw_shell)
        return pw->pw_shell;
    return "/bin/sh";
}

// 从某个 agent 里启动 cerdr 时，环境中带有那次会话的编号和令牌。
// 不能传给新终端，否则其中的 agent 会误以为自己是它的下级。用户自己的设置仍然保留。
static bool belongsToAgent(std::string_view name) {
    for (const std::string_view p :
         {"CLAUDECODE", "AI_AGENT", "CLAUDE_PID", "CLAUDE_EFFORT", "CLAUDE_CODE_ENTRYPOINT",
          "CLAUDE_CODE_EXECPATH", "CLAUDE_CODE_SESSION_", "CLAUDE_CODE_CHILD_",
          "CLAUDE_CODE_MESSAGING_", "CLAUDE_CODE_STARTER_"})
        if (p.ends_with('_') ? name.starts_with(p) : name == p) return true;
    return false;
}

std::vector<std::string> plainEnvironment() {
    std::vector<std::string> out;
    for (char** e = environ; *e; ++e) {
        const char* eq = std::strchr(*e, '=');
        if (eq && !belongsToAgent(std::string_view(*e, static_cast<std::size_t>(eq - *e)))) out.push_back(*e);
    }
    return out;
}

Pty openPty(const PtySpec& spec) {
    std::vector<std::string> argv = spec.argv;
    if (argv.empty()) argv.push_back(userShell());

    // fork 之后的子进程里不能分配内存，参数和环境都提前准备好
    std::vector<std::string> envText = plainEnvironment();
    std::erase_if(envText, [&](const std::string& e) { return spec.env.contains(e.substr(0, e.find('='))); });
    for (const auto& [k, v] : spec.env) envText.push_back(k + "=" + v);

    std::vector<char*> cargv, cenv;
    for (auto& a : argv) cargv.push_back(a.data());
    cargv.push_back(nullptr);
    for (auto& e : envText) cenv.push_back(e.data());
    cenv.push_back(nullptr);

    int errPipe[2];
    if (::pipe2(errPipe, O_CLOEXEC) != 0) throw std::runtime_error(say("无法创建管道"));

    winsize ws{};
    ws.ws_col = static_cast<unsigned short>(spec.cols);
    ws.ws_row = static_cast<unsigned short>(spec.rows);
    int fd = -1;
    const pid_t pid = ::forkpty(&fd, nullptr, nullptr, &ws);
    if (pid < 0) {
        const int e = errno;
        ::close(errPipe[0]);
        ::close(errPipe[1]);
        throw std::runtime_error(say("无法创建终端：{}", std::strerror(e)));
    }
    if (pid == 0) {
        for (int s = 1; s < NSIG; ++s) ::signal(s, SIG_DFL);
        sigset_t none;
        ::sigemptyset(&none);
        ::sigprocmask(SIG_SETMASK, &none, nullptr);
        int failure[2] = {0, 0};  // 失败的步骤（0 进入目录，1 启动程序）和错误码
        if (spec.cwd.empty() || ::chdir(spec.cwd.c_str()) == 0) {
            failure[0] = 1;
            ::execvpe(cargv[0], cargv.data(), cenv.data());
        }
        failure[1] = errno;
        [[maybe_unused]] const auto n = ::write(errPipe[1], failure, sizeof failure);
        ::_exit(127);
    }
    ::close(errPipe[1]);
    ::fcntl(fd, F_SETFD, FD_CLOEXEC);
    ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK);
    return {fd, pid, errPipe[0]};
}

std::string startError(Pty& pty, const PtySpec& spec) {
    // exec 成功时管道自动关闭，读到 0 字节；失败时读到错误码
    int failure[2] = {0, 0};
    ssize_t n;
    do n = ::read(pty.startFd, failure, sizeof failure);
    while (n < 0 && errno == EINTR);
    ::close(pty.startFd);
    pty.startFd = -1;
    if (n != static_cast<ssize_t>(sizeof failure)) return {};
    const std::string program = spec.argv.empty() ? userShell() : spec.argv[0];
    return say("{}：{}", (failure[0] == 0 ? say("无法进入目录 {}", spec.cwd) : say("无法启动 {}", program)), std::strerror(failure[1]));
}

void resizePty(int fd, int cols, int rows, int widthPx, int heightPx) {
    winsize ws{};
    ws.ws_col = static_cast<unsigned short>(cols);
    ws.ws_row = static_cast<unsigned short>(rows);
    ws.ws_xpixel = static_cast<unsigned short>(widthPx);
    ws.ws_ypixel = static_cast<unsigned short>(heightPx);
    ::ioctl(fd, TIOCSWINSZ, &ws);
}

}  // namespace cerdr
