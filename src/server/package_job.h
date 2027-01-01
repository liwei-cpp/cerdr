// 从 git 仓库安装、更新、退回和卸载 mod 与 layout。在单独的进程中运行，见 job.h。
// 规则见 docs/mod-design.md 第 9 节“安装、更新和退回”。
#pragma once
#include "server/json.h"

namespace cerdr {

// p 中的 do 是要做的事，config 是用户的设置目录，cache 存放下载的仓库：
//   package.list     已经安装的
//   package.look     from 中各个仓库里有什么。cached 时只看已经下载的，不联网
//   package.install  items 每项有 kind、id、from 和 commit（用户看到的是哪一次提交）
//   package.missing  mods 每项有 mod 和 from，安装 layout 缺少的
//   package.swap、package.remove  kind 和 id：与上一版对调，卸载
Json packageJob(const Json& p);

}  // namespace cerdr
