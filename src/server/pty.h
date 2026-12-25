// 伪终端和其中的子进程。
//
// 单独成一个模块，以便将来移到独立的小进程中，使更新 server 时不结束 agent
// （docs/architecture.md 第 10 节第 1 条）。
#pragma once
#include <sys/types.h>

#include <map>
#include <string>
#include <vector>

namespace cerdr {

struct PtySpec {
    std::vector<std::string> argv;  // 为空时启动用户的 shell
    std::string cwd;
    std::map<std::string, std::string> env;  // 在当前环境上追加
    int cols = 80, rows = 24;
};

struct Pty {
    int fd = -1;
    pid_t pid = -1;
};

// 失败时抛出 std::runtime_error
Pty openPty(const PtySpec& spec);
// 用户的登录 shell
std::string userShell();
void resizePty(int fd, int cols, int rows, int widthPx, int heightPx);

}  // namespace cerdr
