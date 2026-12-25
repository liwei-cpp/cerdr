#include "server/commands.h"

#include <signal.h>

#include <algorithm>
#include <string>
#include <vector>

#include "common/paths.h"
#include "server/pty.h"
#include "server/uv_handle.h"

namespace cerdr {
namespace {

// 超过时结束命令，只保留前面的部分。每个字节在消息中最多占 6 个，不能超过一条消息的上限
constexpr std::size_t kMaxOutput = 4u << 20;
constexpr int kNormalLimitMs = 30000, kMaxLimitMs = 600000;
constexpr int kLingerMs = 300;  // 命令结束后，它留在后台的程序可能仍占用输出，不再等待

}  // namespace

struct Commands::Running {
    Commands* self;
    Request request;
    Handle<uv_process_t> process;
    Handle<uv_pipe_t> out, err;
    Handle<uv_timer_t> timer;
    std::string outText, errText;
    int code = 0, open = 0;
    bool exited = false, truncated = false, timedOut = false;
    char chunk[65536];

    void kill() {
        // 命令有自己的进程组，它启动的程序一起结束
        if (!exited) ::kill(-process->pid, SIGKILL);
    }
};

Commands::Commands(uv_loop_t* loop, Hub& hub) : loop_(loop) {
    hub.onRequest("command.run", [this](const Request& r) { run(r); });
    hub.onClosed([this](Connection& c) {
        for (Running* x : running_)
            if (x->request.clientSerial() == c.serial) x->kill();
    });
}

void Commands::run(const Request& r) {
    std::vector<std::string> argv;
    if (const auto it = r.params.find("argv"); it != r.params.end() && it->is_array())
        for (const Json& a : *it)
            if (a.is_string()) argv.push_back(a.get<std::string>());
    if (argv.empty()) throw RequestError("bad_request", "缺少 argv");
    // 由 sh 进入目录：目录没有响应时，只有这个命令在等，主循环不受影响
    argv.insert(argv.begin(), {"/bin/sh", "-c", "cd -- \"$1\" && shift && exec \"$@\"", "sh",
                               expandHome(text(r.params, "cwd", "~"))});
    std::vector<char*> args, env;
    for (auto& a : argv) args.push_back(a.data());
    args.push_back(nullptr);
    std::vector<std::string> variables = plainEnvironment();
    for (auto& v : variables) env.push_back(v.data());
    env.push_back(nullptr);

    auto* c = new Running{this, r, {}, {}, {}, {}, {}, {}, 0, 0, false, false, false, {}};
    c->process.reset(new uv_process_t);
    c->process->data = c;
    uv_stdio_container_t io[3];
    io[0].flags = UV_IGNORE;
    int i = 1;
    for (auto* pipe : {&c->out, &c->err}) {
        pipe->reset(new uv_pipe_t);
        uv_pipe_init(loop_, pipe->get(), 0);
        (*pipe)->data = c;
        io[i].flags = static_cast<uv_stdio_flags>(UV_CREATE_PIPE | UV_WRITABLE_PIPE);
        io[i++].data.stream = reinterpret_cast<uv_stream_t*>(pipe->get());
    }
    c->timer.reset(new uv_timer_t);
    uv_timer_init(loop_, c->timer.get());
    c->timer->data = c;

    uv_process_options_t o{};
    o.file = args[0];
    o.args = args.data();
    o.env = env.data();
    o.stdio = io;
    o.stdio_count = 3;
    o.flags = UV_PROCESS_DETACHED;
    o.exit_cb = [](uv_process_t* p, int64_t code, int signal) {
        auto* c = static_cast<Running*>(p->data);
        c->exited = true;
        c->code = signal ? 128 + signal : static_cast<int>(code);
        if (c->open == 0) return c->self->finish(c);
        uv_timer_start(c->timer.get(), [](uv_timer_t* t) {
            auto* c = static_cast<Running*>(t->data);
            c->self->finish(c);
        }, kLingerMs, 0);
    };
    if (const int e = uv_spawn(loop_, c->process.get(), &o); e != 0) {
        delete c;
        throw RequestError("failed", std::string("无法运行命令：") + uv_strerror(e));
    }
    running_.insert(c);
    for (auto* pipe : {c->out.get(), c->err.get()}) {
        ++c->open;
        uv_read_start(
            reinterpret_cast<uv_stream_t*>(pipe),
            [](uv_handle_t* h, size_t, uv_buf_t* b) {
                auto* c = static_cast<Running*>(h->data);
                *b = uv_buf_init(c->chunk, sizeof c->chunk);
            },
            [](uv_stream_t* s, ssize_t n, const uv_buf_t* b) {
                auto* c = static_cast<Running*>(s->data);
                if (n > 0) {
                    std::string& t = reinterpret_cast<uv_stream_t*>(c->out.get()) == s ? c->outText : c->errText;
                    const std::size_t room = kMaxOutput - std::min(kMaxOutput, c->outText.size() + c->errText.size());
                    t.append(b->base, std::min(room, static_cast<std::size_t>(n)));
                    if (static_cast<std::size_t>(n) > room) {
                        c->truncated = true;
                        c->kill();
                    }
                }
                if (n >= 0) return;
                uv_read_stop(s);
                if (--c->open == 0 && c->exited) c->self->finish(c);
            });
    }
    const int limit = std::clamp(num(r.params, "timeout", kNormalLimitMs), 1, kMaxLimitMs);
    uv_timer_start(c->timer.get(), [](uv_timer_t* t) {
        auto* c = static_cast<Running*>(t->data);
        c->timedOut = true;
        c->kill();
    }, static_cast<std::uint64_t>(limit), 0);
}

void Commands::finish(Running* c) {
    running_.erase(c);
    if (c->timedOut)
        c->request.fail("timeout", "命令没有在规定的时间内完成");
    else
        c->request.ok({{"code", c->code}, {"out", c->outText}, {"err", c->errText}, {"truncated", c->truncated}});
    delete c;
}

void Commands::stop() {
    for (Running* c : running_) c->kill();
}

}  // namespace cerdr
