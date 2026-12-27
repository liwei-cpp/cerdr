// git worktree：让每个 agent 有自己的工作目录。规则见 docs/mod-design.md 第 5 节“独立的 worktree”。
// 实际的工作在单独的进程中进行（worktree_job）。每个工作区用过哪些，记在 workspaces 中。
#pragma once
#include <uv.h>

#include "server/background.h"
#include "server/catalog.h"
#include "server/hub.h"

namespace cerdr {

class Worktrees {
public:
    // dir 是后台程序的运行目录，用来认出它的终端里的程序
    Worktrees(uv_loop_t* loop, Hub& hub, const Catalog& catalog, std::string dir);

private:
    Json clean(const char* what, const Json& given) const;
    // 完成后应答 r，然后调用 done
    void run(const Request& r, Json job, int limitMs, Turns::Done done);

    uv_loop_t* loop_;
    Hub& hub_;
    const Catalog& catalog_;
    const std::string dir_;
    Turns creating_;  // 一次只新建一个，自动取的名字不会重复
    Turns removing_;  // 依次删除：判断提交在别处有没有时，不能有别的分支正在消失
};

}  // namespace cerdr
