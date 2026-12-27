// 查看、新建、列出和删除 git worktree。作为单独的进程运行（cerdr-server --worktree <JSON>），由 worktrees 启动：
// 其中运行 git、复制文件，可能很慢，也可能遇到没有响应的目录。
// 规则见 docs/mod-design.md 第 5 节“独立的 worktree”。
#pragma once
#include <string>

namespace cerdr {

// given 是要做的事，在标准输出写一行结果：{"ok":…} 或 {"err":{"code","message"}}。返回进程的退出码
int worktreeJob(const std::string& given);

}  // namespace cerdr
