#include "server/connection.h"

#include <memory>

#include "common/protocol.h"

namespace cerdr {

Json helloMessage() {
    return {{"t", "hello"},
            {"protocol", protocol::kVersion},
            {"role", "server"},
            {"server", CERDR_VERSION},
            {"caps", Json::array({"term", "status", "catalog", "workspace", "trigger", "call", "choices", "tree", "layout", "file", "kinds", "stamps", "layouts", "styles", "makeStyles", "modFolder", "images", "languages", "translations"})}};
}

Connection::Connection(uv_loop_t* loop, bool twoPipes, Events events)
    : twoPipes_(twoPipes), events_(std::move(events)) {
    uv_pipe_init(loop, &in_, 0);
    in_.data = this;
    open_ = 1;
    if (twoPipes_) {
        uv_pipe_init(loop, &out_, 0);
        out_.data = this;
        open_ = 2;
    }
}

void Connection::start() {
    uv_read_start(
        reinterpret_cast<uv_stream_t*>(&in_),
        [](uv_handle_t* h, size_t, uv_buf_t* b) {
            auto* c = static_cast<Connection*>(h->data);
            *b = uv_buf_init(c->chunk_, sizeof c->chunk_);
        },
        [](uv_stream_t* s, ssize_t n, const uv_buf_t* b) {
            auto* c = static_cast<Connection*>(s->data);
            if (n > 0) c->received(b->base, static_cast<std::size_t>(n));
            if (n < 0) c->close();
        });
}

void Connection::received(const char* data, std::size_t n) {
    buffer_.append(data, n);
    std::size_t begin = 0;
    while (!closing_) {
        const auto end = buffer_.find('\n', std::max(begin, scanned_));
        if (end == std::string::npos) break;
        if (end > begin) {
            Json m = Json::parse(buffer_.begin() + static_cast<std::ptrdiff_t>(begin),
                                 buffer_.begin() + static_cast<std::ptrdiff_t>(end), nullptr,
                                 false);
            if (!m.is_object()) return close();  // 不是本协议的数据
            events_.message(*this, std::move(m));
        }
        begin = end + 1;
    }
    buffer_.erase(0, begin);
    scanned_ = buffer_.size();
    if (buffer_.size() > protocol::kMaxMessage) close();
}

void Connection::send(const Json& m) {
    // 终端程序可能输出无效的 UTF-8，替换后发送
    sendLine(m.dump(-1, ' ', false, Json::error_handler_t::replace));
}

void Connection::sendLine(std::string line) {
    if (closing_) return;
    struct Write {
        uv_write_t req;
        std::string data;
    };
    auto w = std::make_unique<Write>();
    w->data = std::move(line);
    w->data += '\n';
    w->req.data = w.get();
    uv_buf_t b = uv_buf_init(w->data.data(), static_cast<unsigned>(w->data.size()));
    const int r = uv_write(&w->req, stream(), &b, 1, [](uv_write_t* req, int status) {
        std::unique_ptr<Write> done(static_cast<Write*>(req->data));
        auto* c = static_cast<Connection*>(req->handle->data);
        if (c->closing_) return;
        if (status < 0) return c->close();
        if (c->queued() == 0 && c->events_.drained) c->events_.drained(*c);
    });
    if (r == 0)
        [[maybe_unused]] auto* released = w.release();
    else
        close();
}

void Connection::close() {
    if (closing_) return;
    closing_ = true;
    uv_close(reinterpret_cast<uv_handle_t*>(&in_), onClosed);
    if (twoPipes_) uv_close(reinterpret_cast<uv_handle_t*>(&out_), onClosed);
}

void Connection::onClosed(uv_handle_t* h) {
    auto* c = static_cast<Connection*>(h->data);
    if (--c->open_ > 0) return;
    if (c->events_.closed) c->events_.closed(*c);
    delete c;
}

}  // namespace cerdr
