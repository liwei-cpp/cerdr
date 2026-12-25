// 消息中心：管理连接，按名称把请求交给登记过的模块，把事件发给窗口。
//
// 不认识具体的请求。增加一种能力时，由新的模块在这里登记，不需要修改本文件。
// 模块划分见 docs/architecture.md 第 1 节。
#pragma once
#include <uv.h>

#include <functional>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "server/connection.h"
#include "server/json.h"

namespace cerdr {

struct RequestError : std::runtime_error {
    std::string code;
    RequestError(std::string c, const std::string& m) : std::runtime_error(m), code(std::move(c)) {}
};

class Hub;

// 一个等待应答的请求，必须恰好应答一次。
// 可以复制保存，等工作完成后再应答；那时窗口可能已经关闭，应答会被丢弃。
class Request {
public:
    // error 为空表示成功
    using Reply = std::function<void(const Json& ok, const RequestError* error)>;

    Request(Hub& hub, std::uint64_t client, Json params, Reply reply)
        : params(std::move(params)), hub_(&hub), client_(client), reply_(std::move(reply)) {}

    Json params;
    // 发出请求的连接，已经断开或由 server 自己发起时为空
    Connection* client() const;
    std::uint64_t clientSerial() const { return client_; }
    void ok(Json result = Json::object()) const;
    void fail(const std::string& code, const std::string& message) const;

private:
    Hub* hub_;
    std::uint64_t client_;
    Reply reply_;
};

class Hub {
public:
    using Handler = std::function<void(const Request&)>;
    using Input = std::function<void(Connection&, const Json&)>;
    using ClientEvent = std::function<void(Connection&)>;
    using Listener = std::function<void(const Json&)>;

    // 由模块登记。处理请求时抛出的异常会成为错误应答。
    // 参数中的终端或 machine 属于其它机器时，转交给那台机器
    void onRequest(const std::string& method, Handler h) { requests_[method] = {std::move(h), false}; }
    // 始终由本机处理，例如工作区：它属于本机，其中的终端可以在其它机器上
    void onLocalRequest(const std::string& method, Handler h) { requests_[method] = {std::move(h), true}; }
    // 没有应答的消息，例如按键
    void onInput(const std::string& type, Input h) { inputs_[type] = std::move(h); }
    void onClosed(ClientEvent h) { closed_.push_back(std::move(h)); }
    void onDrained(ClientEvent h) { drained_.push_back(std::move(h)); }
    // 发给所有窗口的事件，包括其它机器发来的
    void onEvent(Listener h) { listeners_.push_back(std::move(h)); }

    // 模块之间用请求配合，与窗口的请求走同样的路线，因此对其它机器同样有效。
    // client 是代表哪个窗口发出，没有时为 0
    void call(std::uint64_t client, const std::string& method, Json params, Request::Reply done);

    // 允许其它机器发来的事件，以及转交给谁。没有登记的一律丢弃
    enum class Audience { Everyone, Viewers };
    void allowRemoteEvent(const std::string& type, Audience a) { remoteEvents_[type] = a; }
    std::optional<Audience> remoteEvent(const std::string& type) const;

    // 发往其它机器的消息由谁转交
    struct Remote {
        virtual ~Remote() = default;
        virtual void forwardRequest(const Request& r, const std::string& machine, const std::string& method) = 0;
        virtual void forwardInput(Connection& c, const std::string& machine, Json message) = 0;
    };
    void setRemote(Remote& r) { remote_ = &r; }

    void accept(uv_stream_t* listener);
    Connection* client(std::uint64_t serial) const;
    // 是否有这种身份的连接，例如 window
    bool connected(const std::string& role) const;
    void broadcast(const Json& event);

private:
    void received(Connection& c, Json m);
    void dispatch(const Request& r, const std::string& method);

    std::uint64_t nextSerial_ = 1;
    std::map<std::uint64_t, Connection*> clients_;
    struct Entry {
        Handler handler;
        bool local;
    };
    std::map<std::string, Entry> requests_;
    std::map<std::string, Input> inputs_;
    std::map<std::string, Audience> remoteEvents_;
    std::vector<ClientEvent> closed_, drained_;
    std::vector<Listener> listeners_;
    Remote* remote_ = nullptr;
};

}  // namespace cerdr
