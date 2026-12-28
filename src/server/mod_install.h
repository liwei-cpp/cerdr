// 从 git 仓库取得 mod。在单独的进程中运行，见 job.h。规则见 docs/mod-design.md 第 5 节“切换 layout”。
#pragma once
#include "server/json.h"

namespace cerdr {

// p 中的 mods 每项有 mod 和 from（仓库的地址，可以加上 #子目录），放进 into 中与 mod 同名的目录。
// 一个失败不影响其余的，返回 {"installed":[名称],"failed":[{"mod","message"}]}
Json installMods(const Json& p);

}  // namespace cerdr
