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
    int startFd = -1;  // 可读时表示启动有了结果，用 startError 取得
};

// 不等待程序启动：目录可能没有响应，使子进程停在进入目录这一步。
// 无法创建终端时抛出 std::runtime_error
Pty openPty(const PtySpec& spec);
// 启动失败的原因，成功时为空。只能在 startFd 可读或子进程结束后调用一次，会关闭 startFd
std::string startError(Pty& pty, const PtySpec& spec);
// 当前的环境变量，去掉属于某个 agent 会话的。每项写作 名称=值
std::vector<std::string> plainEnvironment();
// 用户的登录 shell
std::string userShell();
void resizePty(int fd, int cols, int rows, int widthPx, int heightPx);

}  // namespace cerdr
