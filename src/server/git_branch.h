#pragma once
#include <string>

namespace cerdr {
// 目录所在 git 仓库的当前分支；游离状态时为提交编号的前 7 位；不在仓库中时为空。
// 只读取 .git 里的文件，不启动 git。
std::string gitBranch(const std::string& folder);
}  // namespace cerdr
