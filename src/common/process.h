// 查看别的进程：一个程序在哪个终端里运行，shell 有没有准备好。
#pragma once
#include <sys/types.h>

#include <cstdint>
#include <string>
#include <vector>

namespace cerdr {

// 进程所在的终端（内核给出的编号），没有终端、进程已经结束或系统不支持时为 0
std::uint64_t terminalOf(pid_t pid);
// 从 pid 往上第一个有终端的进程，返回它的终端。hook 之类的后台命令自己没有终端
std::uint64_t terminalAbove(pid_t pid);
// shell 正在运行启动脚本中的程序。这时还没有开始作业控制，它们与 shell 在同一个进程组，
// 而用户以后运行的程序有自己的组
bool startingUp(pid_t shell);

// 进程启动的时间（内核给出的，只用来比较），没有这个进程时为 0。编号会重复使用，与时间一起才能确定是哪个
std::uint64_t startOf(pid_t pid);
bool ended(pid_t pid);  // 已经结束，包括上级还没有处理的

struct Program {
    pid_t pid = 0;
    std::string name, folder;  // folder 是它所在的目录
};
std::vector<Program> programs();  // 用户自己的全部程序
std::string environmentOf(pid_t pid, const std::string& name);  // 启动时的环境变量，没有或不能读取时为空

}  // namespace cerdr
