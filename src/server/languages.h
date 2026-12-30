// 语言服务器：检查代码、说明和补全的程序，例如 clangd，遵循 LSP。怎样运行由语言 mod 说明，在文件所在的机器上运行。
// 这里只启动、传送消息和结束，不理解消息的内容，理解的是编辑器。
//
// 每个语言服务器属于启动它的面板。连接断开时结束；一段时间没有人读取它的消息时也结束，
// 因此窗口意外退出、与别的机器断开以后都不会留下。
#pragma once
#include <uv.h>

#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

#include "server/hub.h"

namespace cerdr {

class Languages {
public:
    Languages(uv_loop_t* loop, Hub& hub);
    ~Languages();
    // server 退出时，结束全部
    void stop();

private:
    struct Server;
    // 同一个面板、同一个目录、同样的命令只运行一份：连接，面板（owner），目录，命令
    using Key = std::tuple<std::uint64_t, std::string, std::string, std::vector<std::string>>;

    void start(const Request& r);
    void run(const Request& r, Key key, const std::string& root);
    void send(const Request& r);
    void read(const Request& r);
    void deliver(Server& s);
    void end(Server& s);
    Server& find(const Request& r);

    uv_loop_t* loop_;
    std::map<std::string, Server*> servers_;  // 编号 → 可以使用的，不包括正在结束的
    std::uint64_t next_ = 1;
};

}  // namespace cerdr
