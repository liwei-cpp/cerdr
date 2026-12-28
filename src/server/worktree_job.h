// 查看、新建、列出和删除 git worktree。在单独的进程中运行，见 job.h；由 worktrees 启动。
// 规则见 docs/mod-design.md 第 5 节“独立的 worktree”。
#pragma once
#include "server/json.h"

namespace cerdr {

// p 是要做的事，返回结果，做不到时抛出 Failure
Json worktreeJob(const Json& p);

}  // namespace cerdr
