// 一条双向字节流上的消息收发，每行一个 JSON。
// 可以是套接字，也可以是子进程的标准输入输出，上层不需要区分。
#pragma once
#include <uv.h>

#include <functional>
#include <string>

#include "server/json.h"

namespace cerdr {

// 连接后双方首先发送的消息
Json helloMessage();

class Connection {
public:
    struct Events {
        std::function<void(Connection&, Json)> message;
        std::function<void(Connection&)> closed;  // 返回后对象即被释放
        std::function<void(Connection&)> drained;
    };

    // twoPipes：读写使用不同的管道（子进程）；否则使用同一个套接字
    Connection(uv_loop_t* loop, bool twoPipes, Events events);
    uv_pipe_t* input() { return &in_; }
    uv_pipe_t* output() { return twoPipes_ ? &out_ : &in_; }

    void start();
    void send(const Json& message);
    void sendLine(std::string line);  // line 是完整的 JSON，不含换行
    std::size_t queued() { return uv_stream_get_write_queue_size(stream()); }
    void close();

    // 由 server 使用
    bool greeted = false;
    std::string role;
    std::uint64_t serial = 0;

private:
    ~Connection() = default;
    uv_stream_t* stream() { return reinterpret_cast<uv_stream_t*>(output()); }
    void received(const char* data, std::size_t n);
    static void onClosed(uv_handle_t* h);

    bool twoPipes_, closing_ = false;
    int open_ = 0;
    uv_pipe_t in_{}, out_{};
    std::string buffer_;
    std::size_t scanned_ = 0;
    char chunk_[65536];
    Events events_;
};

}  // namespace cerdr
