#pragma once
#include <string>

namespace cerdr {
// 目录在 git 仓库中的位置，不在仓库中时都为空
struct GitPlace {
    std::string repo;     // 所在的工作目录的根，worktree 是它自己的目录
    std::string branch;   // 当前分支；游离状态时为提交编号的前 7 位
    std::string project;  // 主仓库所在的目录，同一仓库的各个 worktree 相同；子模块是单独的项目
    bool operator==(const GitPlace&) const = default;
};
// 只读取 .git 里的文件，不启动 git。目录可能没有响应，不能在主循环中调用
GitPlace gitPlace(const std::string& folder);
}  // namespace cerdr
