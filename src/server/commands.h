// 替 mod 运行命令，例如 git。命令在终端所在的机器上运行，因此由 server 而不是窗口执行。
#pragma once
#include <uv.h>

#include <set>

#include "server/hub.h"

namespace cerdr {

class Commands {
public:
    Commands(uv_loop_t* loop, Hub& hub);
    // server 退出时，结束仍在运行的命令
    void stop();

private:
    struct Running;
    void run(const Request& r);
    void finish(Running* c);

    uv_loop_t* loop_;
    std::set<Running*> running_;
};

}  // namespace cerdr
