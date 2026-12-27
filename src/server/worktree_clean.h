// 列出和删除 git worktree，不论由谁新建。能不能删除、默认删除哪些，都在这里决定。
// 规则见 docs/mod-design.md 第 5 节“独立的 worktree”。只用在单独的进程中。
#pragma once
#include <string>

#include "server/json.h"

namespace cerdr {

// 在 git 自己的记录里注明由 cerdr 新建，branch 是一起新建的分支。删除 worktree 时，git 会一起删掉它
void markOwn(const std::string& path, const std::string& branch);

// p 中有 worktrees（{path, project} 的数组）时只列出这些，否则是 folder 所在的项目的全部，不包括主目录。
// terms 是即将关闭的终端，其中的程序不算正在使用；dir 是它们所属的后台程序
Json listWorktrees(const std::string& folder, const Json& p);
// 删除 p 的 worktrees 中的每一个：{path, project, discard}，discard 表示用户同意丢掉其中的内容。
// terms 和 dir 同上，先等它们结束。结果是 removed（路径）和 note（需要告诉用户的）
Json removeWorktrees(const Json& p);

}  // namespace cerdr
