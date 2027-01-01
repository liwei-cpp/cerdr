#include "common/process.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>

namespace cerdr {
namespace {

struct Info {
    pid_t parent = 0, group = 0;
    std::uint64_t terminal = 0, start = 0;
    char state = 0;  // 没有这个进程时为 0
};

// 目前只支持 Linux。其它系统上得不到结果，使用它的功能不起作用
Info infoOf(pid_t pid) {
    std::ifstream in("/proc/" + std::to_string(pid) + "/stat");
    std::string all;
    std::getline(in, all);
    const auto name = all.rfind(')');  // 名字中可能有空格和括号
    if (name == std::string::npos) return {};
    std::istringstream rest(all.substr(name + 1));
    Info info;
    long session = 0, terminal = 0;
    if (rest >> info.state >> info.parent >> info.group >> session >> terminal) info.terminal = static_cast<std::uint32_t>(terminal);
    std::string skipped;
    for (int i = 0; i < 14; ++i) rest >> skipped;
    rest >> info.start;
    return info;
}

}  // namespace

std::uint64_t terminalOf(pid_t pid) { return infoOf(pid).terminal; }

std::uint64_t terminalAbove(pid_t pid) {
    for (int depth = 0; pid > 1 && depth < 64; ++depth) {
        const Info i = infoOf(pid);
        if (i.terminal) return i.terminal;
        pid = i.parent;
    }
    return 0;
}

bool startingUp(pid_t shell) {
    const std::string id = std::to_string(shell);
    std::ifstream in("/proc/" + id + "/task/" + id + "/children");
    for (pid_t child = 0; in >> child;)
        if (infoOf(child).group == shell) return true;
    return false;
}

std::uint64_t startOf(pid_t pid) { return infoOf(pid).start; }

bool ended(pid_t pid) {
    const char state = infoOf(pid).state;
    return !state || state == 'Z' || state == 'X';
}

std::vector<Program> programs() {
    namespace fs = std::filesystem;
    std::vector<Program> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator("/proc", ec)) {
        const std::string id = e.path().filename().string();
        if (!std::ranges::all_of(id, [](char c) { return c >= '0' && c <= '9'; })) continue;
        const fs::path folder = fs::read_symlink(e.path() / "cwd", ec);  // 只能读到自己的
        if (ec) continue;
        Program p{std::stoi(id), {}, folder.string()};
        std::ifstream comm(e.path() / "comm");
        std::getline(comm, p.name);
        out.push_back(std::move(p));
    }
    return out;
}

std::string environmentOf(pid_t pid, const std::string& name) {
    // 刚启动和正在结束的一瞬间读不到，稍后再读，电脑很忙时可能要等一会儿。别的用户的程序总是读不到
    for (int tries = 0; tries < 500 && !ended(pid); ++tries) {
        errno = 0;
        std::ifstream in("/proc/" + std::to_string(pid) + "/environ");
        if (!in.is_open() && (errno == EACCES || errno == EPERM)) break;
        bool any = false;
        for (std::string one; std::getline(in, one, '\0'); any = true)
            if (one.starts_with(name + "=")) return one.substr(name.size() + 1);
        if (any) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return {};
}

}  // namespace cerdr
