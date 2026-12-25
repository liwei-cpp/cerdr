// 后台主控程序：创建各个模块，接受连接，直到收到停止请求。
// 具体的能力都在模块中，见 docs/architecture.md 第 1 节。
#pragma once
#include <uv.h>

#include <string>
#include <vector>

#include "server/files.h"
#include "server/hub.h"
#include "server/machines.h"
#include "server/terminals.h"

namespace cerdr {

class Server {
public:
    Server(std::string dir, std::vector<MachineSpec> machines);
    ~Server();
    // 运行直到收到停止请求。目录已被另一个 server 使用时返回 false
    bool run();

private:
    std::string dir_;
    uv_loop_t loop_{};
    int lockFd_ = -1;
    uv_pipe_t listener_{};
    uv_signal_t childSignal_{}, termSignal_{}, intSignal_{};
    Hub hub_;
    Files files_;
    Machines machines_;
    Terminals terminals_;
};

}  // namespace cerdr
