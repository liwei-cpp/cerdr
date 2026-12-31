// 命令行程序，供用户、脚本和 agent 使用。不带参数时打开窗口。
#include <sys/socket.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <exception>
#include <map>
#include <nlohmann/json.hpp>
#include <optional>
#include <stdexcept>
#include <string>

#include "cli/agent.h"
#include "cli/functions.h"
#include "cli/hook.h"
#include "common/language.h"
#include "common/launch.h"
#include "common/paths.h"
#include "common/protocol.h"
#include "common/say.h"

namespace {

using Json = nlohmann::json;
using cerdr::say;

std::string usage() {
    return say(
        "用法：cerdr [命令]\n"
        "  （无参数）      打开窗口，新终端位于当前目录\n"
        "  --safe          打开窗口，只加载自带的 mod。装上的 mod 有问题时使用\n"
        "  ls              列出终端及其状态\n"
        "  read <终端>     输出终端中的文字，例如 cerdr read local/t1\n"
        "  close <终端>    关闭终端\n"
        "  stop            停止后台程序，所有终端随之结束\n"
        "\n供终端里的 agent 和脚本使用：\n"
        "  functions [功能] [--json]                       列出可以使用的功能\n"
        "  call <功能> [--输入 值]... [--with mod] [--wait]  使用一个功能，--wait 等待用户完成并输出结果\n"
        "  wait <调用编号>                                 等待已经发起的调用\n"
        "  cancel <调用编号>                               取消调用\n"
        "  agent <名字> <任务> [--worktree <新分支>] [--folder <目录>]\n"
        "                                                 另开一个 Claude Code 做这件事，在窗口里能看到它\n"
        "  skill [install|remove]                         供 Claude Code 阅读的说明：查看、安装或删除\n"
        "  confirm [on|off]                               Claude Code 修改文件之前，先在窗口中显示对比，由你决定\n"
        "  styles [<layout>]                              检查各个 mod 的样式，默认是正在使用的 layout\n"
        "  styles reset <mod> [<layout>]                  把其中一个收起来，以后能换回去\n");
}

class Client {
public:
    explicit Client(int fd) : fd_(fd) {
        send({{"t", "hello"}, {"protocol", cerdr::protocol::kVersion}, {"role", "cli"},
              {"caps", Json::array()}});
        if (receive().value("t", "") != "hello") throw std::runtime_error(say("后台程序没有应答"));
    }
    ~Client() { ::close(fd_); }

    Json request(const std::string& method, Json params = Json::object()) {
        send({{"t", "req"}, {"id", 1}, {"m", method}, {"p", std::move(params)}});
        for (;;) {
            const Json m = receive();
            if (m.value("t", "") != "res") continue;
            if (m.contains("err")) throw std::runtime_error(m["err"].value("message", say("失败")));
            return m["ok"];
        }
    }

private:
    void send(const Json& m) {
        const std::string s = m.dump() + "\n";
        for (std::size_t i = 0; i < s.size();) {
            const ssize_t n = ::send(fd_, s.data() + i, s.size() - i, MSG_NOSIGNAL);
            if (n <= 0) throw std::runtime_error(say("与后台程序的连接已断开"));
            i += static_cast<std::size_t>(n);
        }
    }
    Json receive() {
        for (;;) {
            if (const auto end = buffer_.find('\n'); end != std::string::npos) {
                Json m = Json::parse(buffer_.substr(0, end));
                buffer_.erase(0, end + 1);
                return m;
            }
            char b[65536];
            const ssize_t n = ::read(fd_, b, sizeof b);
            if (n <= 0) throw std::runtime_error(say("与后台程序的连接已断开"));
            buffer_.append(b, static_cast<std::size_t>(n));
        }
    }
    int fd_;
    std::string buffer_;
};

}  // namespace

int main(int argc, char** argv) {
    try {
        cerdr::setLanguage(cerdr::interfaceLanguage());
        const bool safe = argc == 2 && std::strcmp(argv[1], "--safe") == 0;
        if (argc == 1 || safe) {
            const std::string w = cerdr::siblingProgram("cerdr-window");
            ::execlp(w.c_str(), w.c_str(), safe ? "--safe" : nullptr, nullptr);
            throw std::runtime_error(say("无法启动 {}：{}", w, std::strerror(errno)));
        }
        const std::string cmd = argv[1];
        if (cmd == "hook") {
            // 出现任何问题都不能影响 Claude Code，由它自己询问用户
            try {
                std::optional<Client> client;
                cerdr::hookCommand([&]() -> cerdr::SendRequest {
                    const int fd = cerdr::connectServer(cerdr::runtimeDir());
                    if (fd < 0) throw std::runtime_error(say("后台程序没有运行"));
                    client.emplace(fd);
                    return [&](const std::string& method, cerdr::Json p) { return client->request(method, std::move(p)); };
                });
            } catch (const std::exception&) {
            }
            return 0;
        }
        const bool function = cmd == "functions" || cmd == "call" || cmd == "wait" || cmd == "cancel" || cmd == "skill" ||
                              cmd == "confirm" || cmd == "styles";
        const bool needsTerm = cmd == "read" || cmd == "close";
        const bool agent = cmd == "agent";
        if (!function && !agent && ((cmd != "ls" && cmd != "stop" && !needsTerm) || argc != (needsTerm ? 3 : 2))) {
            const bool help = cmd == "--help" || cmd == "help";
            std::fputs(usage().c_str(), help ? stdout : stderr);
            return help ? 0 : 2;
        }
        const int fd = cerdr::connectServer(cerdr::runtimeDir());
        if (fd < 0) {
            std::fprintf(stderr, "%s\n", say("后台程序没有运行").c_str());
            return 1;
        }
        Client client(fd);
        const cerdr::SendRequest send = [&](const std::string& method, cerdr::Json p) { return client.request(method, std::move(p)); };
        if (function) return cerdr::functionCommand(cmd, {argv + 2, argv + argc}, send);
        if (agent) return cerdr::agentCommand({argv + 2, argv + argc}, send);
        if (cmd == "ls") {
            const Json r = client.request("term.list"), all = client.request("workspace.list");
            std::map<std::string, std::string> names;  // 终端 → 所在工作区的名字
            for (const Json& w : all["workspaces"])
                for (const Json& p : w["panels"]) names[p["input"].value("term", "")] = w.value("name", "");
            for (const Json& t : r["terms"]) {
                std::string name = names[t.value("term", "")];
                for (const char* k : {"name", "title"})
                    if (name.empty()) name = t.value(k, "");
                std::printf("%s\t%s\t%s\t%s\n", t.value("term", "").c_str(),
                            t["status"].is_object() ? t["status"].value("state", "").c_str() : "-", name.c_str(),
                            t.value("cwd", "").c_str());
            }
        } else if (cmd == "stop") {
            client.request("server.stop");
        } else {
            const Json r = client.request("term." + cmd, {{"term", argv[2]}});
            if (cmd == "read") std::printf("%s\n", r.value("text", "").c_str());
        }
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "cerdr: %s\n", e.what());
        return 1;
    }
}
