// 查看别的进程：一个程序在哪个终端里运行，shell 有没有准备好。
#pragma once
#include <sys/types.h>

#include <cstdint>

namespace cerdr {

// 进程所在的终端（内核给出的编号），没有终端、进程已经结束或系统不支持时为 0
std::uint64_t terminalOf(pid_t pid);
// 从 pid 往上第一个有终端的进程，返回它的终端。hook 之类的后台命令自己没有终端
std::uint64_t terminalAbove(pid_t pid);
// shell 正在运行启动脚本中的程序。这时还没有开始作业控制，它们与 shell 在同一个进程组，
// 而用户以后运行的程序有自己的组
bool startingUp(pid_t shell);

}  // namespace cerdr
