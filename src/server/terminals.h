// 本机的全部终端：处理 term.* 请求和输入，检查程序是否结束。
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "server/session.h"

namespace cerdr {

class Terminals {
public:
    // dir 是 server 的运行目录，终端里的程序通过它找到 cerdr
    Terminals(uv_loop_t* loop, Hub& hub, Files& files, std::string dir);
    // 其它模块要求在新建的终端中加入的环境变量
    std::function<std::vector<std::pair<std::string, std::string>>()> environment;
    void setColors(const TerminalColors& colors);  // 已经打开的也随之变化
    void processesExited();  // 收到 SIGCHLD
    void stop();
    void setCurrent(const std::string& term) { current_ = term; }
    // 用户正看着这个终端，并且这么多毫秒以内操作过
    bool attended(const std::string& term, std::uint64_t ms) const;

private:
    void create(const Request& r);
    bool owns(const Json& params) const;
    Session& find(const Json& params) const;
    void remove(const std::string& id, int code);

    uv_loop_t* loop_;
    Hub& hub_;
    Files& files_;
    std::string dir_;
    TerminalColors colors_;
    std::uint64_t nextId_ = 1;
    std::string current_;  // 用户最近查看的终端，可能在其它机器上
    std::map<std::string, std::unique_ptr<Session>> sessions_;
    std::vector<pid_t> abandoned_;  // 启动超时而放弃的进程，结束后仍要回收
    Handle<uv_timer_t> ticker_;
};

}  // namespace cerdr
