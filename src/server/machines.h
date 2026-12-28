// 其它机器：建立连接，转交请求和事件，改写地址，丢弃不允许的消息。
#pragma once
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "server/hub.h"

namespace cerdr {

struct MachineSpec {
    std::string name;
    std::vector<std::string> argv;  // 连接方式，例如 ssh box cerdr-server --stdio
};

class Machines : public Hub::Remote {
public:
    Machines(uv_loop_t* loop, Hub& hub, std::vector<MachineSpec> specs);
    ~Machines() override;
    void forwardRequest(const Request& r, const std::string& machine, const std::string& method) override;
    void forwardInput(Connection& c, const std::string& machine, Json message) override;
    void stop();
    // 其它机器也要知道的事，例如终端的颜色。没有连接的，连接以后再告诉它；同一个 method 只留最后一次
    void tell(const std::string& method, Json params);

    // 用户正在看其它机器上的某个终端
    std::function<void(const std::string& term)> focused;

private:
    struct Machine;
    void connect(Machine& m);
    void received(Machine& m, Json message);
    void lost(Machine& m);
    void clientClosed(Connection& c);

    uv_loop_t* loop_;
    Hub& hub_;
    std::map<std::string, std::unique_ptr<Machine>> machines_;
    std::map<std::string, Json> told_;
};

}  // namespace cerdr
