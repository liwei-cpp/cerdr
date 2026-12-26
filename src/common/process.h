// 查看别的进程。只用来判断一个程序在哪个终端里运行。
#pragma once
#include <sys/types.h>

#include <cstdint>

namespace cerdr {

// 进程所在的终端（内核给出的编号），没有终端、进程已经结束或系统不支持时为 0
std::uint64_t terminalOf(pid_t pid);
// 从 pid 往上第一个有终端的进程，返回它的终端。hook 之类的后台命令自己没有终端
std::uint64_t terminalAbove(pid_t pid);

}  // namespace cerdr
