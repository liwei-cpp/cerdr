#include "common/process.h"

#include <fstream>
#include <sstream>
#include <string>

namespace cerdr {
namespace {

struct Info {
    pid_t parent = 0;
    std::uint64_t terminal = 0;
};

// 目前只支持 Linux。其它系统上得不到结果，使用它的功能不起作用
Info infoOf(pid_t pid) {
    std::ifstream in("/proc/" + std::to_string(pid) + "/stat");
    std::string all;
    std::getline(in, all);
    const auto name = all.rfind(')');  // 名字中可能有空格和括号
    if (name == std::string::npos) return {};
    std::istringstream rest(all.substr(name + 1));
    std::string state;
    Info info;
    long group = 0, session = 0, terminal = 0;
    if (rest >> state >> info.parent >> group >> session >> terminal) info.terminal = static_cast<std::uint32_t>(terminal);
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

}  // namespace cerdr
