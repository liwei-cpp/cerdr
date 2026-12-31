#include "server/languages.h"

#include <signal.h>
#include <unistd.h>

#include <algorithm>
#include <charconv>
#include <deque>
#include <filesystem>
#include <format>
#include <optional>
#include <string_view>

#include "common/git_place.h"
#include "common/say.h"
#include "server/background.h"
#include "server/child.h"
#include "server/uv_handle.h"

namespace fs = std::filesystem;

namespace cerdr {
namespace {

constexpr std::size_t kMaxMessage = 4u << 20;  // 每个字节在消息中最多占 6 个，不能超过一条消息的上限
constexpr std::size_t kMaxWaiting = 4u << 20;  // 还没有取走的超过它时，先不读取语言服务器的输出
constexpr std::size_t kKeptErrors = 2000;      // 只留最后的部分，意外结束时说明原因
constexpr int kWaitMs = 25000;                 // 没有消息时，过这么久先应答一次
constexpr int kForgetMs = 60000;               // 这么久没有人读取时结束
constexpr int kKillMs = 2000;                  // 请它结束以后，最多等这么久
constexpr int kLingerMs = 300;                 // 它启动的程序可能仍占用输出，不再等待

std::vector<std::string> texts(const Json& p, const char* key) {
    std::vector<std::string> out;
    if (const auto it = p.find(key); it != p.end() && it->is_array())
        for (const Json& a : *it)
            if (a.is_string()) out.push_back(a.get<std::string>());
    return out;
}

bool installed(const std::string& program) {
    std::error_code ec;
    const auto runs = [&](const fs::path& p) { return ::access(p.c_str(), X_OK) == 0 && fs::is_regular_file(p, ec); };
    if (program.contains('/')) return runs(program);
    const char* path = ::getenv("PATH");
    std::string_view rest = path ? path : "/usr/local/bin:/usr/bin:/bin";
    while (true) {
        const auto end = std::min(rest.find(':'), rest.size());
        if (end > 0 && runs(fs::path(rest.substr(0, end)) / program)) return true;
        if (end == rest.size()) return false;
        rest.remove_prefix(end + 1);
    }
}

struct Place {
    std::string root;    // 项目的目录，不在项目里时为空
    std::string folder;  // 在哪里运行
    std::string needed;  // needs 中找到的那个文件在哪个目录里。它是链接时，是真正的文件所在的
    std::string error;   // 不能运行时是错误的种类
};

// 从文件所在的目录往上，直到仓库的根，找 needs 中的任何一个
Place placeOf(const std::string& file, const std::vector<std::string>& needs, const std::string& program) {
    const fs::path folder = fs::path(file).parent_path();
    Place p{gitPlace(folder).repo, {}, {}, {}};
    if (!installed(program)) return {{}, {}, {}, "not_installed"};
    std::error_code ec;
    fs::path found;
    for (fs::path at = folder; found.empty(); at = at.parent_path()) {
        for (const std::string& n : needs) {
            const fs::path real = fs::canonical(at / n, ec);
            if (ec) continue;
            found = at;
            p.needed = real.parent_path();
            break;
        }
        if (at == p.root || at == at.parent_path()) break;
    }
    if (!needs.empty() && found.empty()) return {{}, {}, {}, "not_built"};
    if (p.root.empty()) p.root = found;
    p.folder = p.root.empty() ? folder : fs::path(p.root);
    return p;
}

}  // namespace

struct Languages::Server {
    Languages* self = nullptr;
    std::string id;
    Key key;
    std::string root;
    Handle<uv_process_t> process;
    Handle<uv_pipe_t> in, out, err;
    Handle<uv_timer_t> timer;  // 等着读取、没有人读取，结束以后是等它真的结束
    std::uint64_t forget = kForgetMs;

    std::string buffer;  // 还不完整的输出
    std::deque<std::string> messages;
    std::size_t waiting = 0;  // messages 的总长度
    std::optional<Request> reader;
    std::string errors, problem;  // problem 是由这里结束它的原因
    int code = 0;
    bool paused = false, ending = false;
    bool closed = false, exited = false, finished = false;  // 不再输出，已经结束，两者都是（或者不再等前者）
    char chunk[65536];

    uv_stream_t* output() const { return reinterpret_cast<uv_stream_t*>(out.get()); }
    void kill(int signal) const {
        if (!exited) ::kill(-process->pid, signal);
    }
    void after(std::uint64_t ms, uv_timer_cb what) { uv_timer_start(timer.get(), what, ms, 0); }
    void forgetLater() {
        after(forget, [](uv_timer_t* t) {
            auto* s = static_cast<Server*>(t->data);
            s->self->end(*s);
        });
    }
    void listen();
    void received(std::string_view more);
    void gone();
};

Languages::Languages(uv_loop_t* loop, Hub& hub) : loop_(loop) {
    hub.onRequest("language.start", [this](const Request& r) { start(r); });
    hub.onRequest("language.send", [this](const Request& r) { send(r); });
    hub.onRequest("language.read", [this](const Request& r) { read(r); });
    hub.onRequest("language.stop", [this](const Request& r) {
        end(find(r));
        r.ok();
    });
    hub.onClosed([this](Connection& c) {
        std::vector<Server*> own;
        for (const auto& [id, s] : servers_)
            if (std::get<0>(s->key) == c.serial) own.push_back(s);
        for (Server* s : own) end(*s);
    });
}

Languages::~Languages() = default;

void Languages::stop() {
    for (const auto& [id, s] : servers_) s->kill(SIGTERM);
}

Languages::Server& Languages::find(const Request& r) {
    const auto it = servers_.find(text(r.params, "server"));
    if (it == servers_.end()) throw RequestError("unknown", say("这个语言服务器已经结束"));
    return *it->second;
}

void Languages::start(const Request& r) {
    const std::string file = expandHome(text(r.params, "file"));
    const std::vector<std::string> argv = texts(r.params, "argv");
    if (!file.starts_with('/') || argv.empty()) throw RequestError("bad_request", say("缺少 file 或 argv"));
    const auto place = std::make_shared<Place>();
    inBackground(
        loop_, [=, needs = texts(r.params, "needs")] { *place = placeOf(file, needs, argv[0]); },
        [=, this] {
            if (!r.client()) return;  // 期间窗口关闭了
            if (place->error == "not_installed") return r.fail(place->error, say("没有安装 {}", argv[0]));
            if (place->error == "not_built") return r.fail(place->error, say("这个项目还没有编译过"));
            Key key{r.clientSerial(), text(r.params, "owner"), place->folder, argv};
            for (std::string& a : std::get<3>(key))
                if (const auto at = a.find("{needs}"); at != std::string::npos) a.replace(at, 7, place->needed);
            for (const auto& [id, s] : servers_)
                if (s->key == key && !s->exited) return r.ok({{"server", id}, {"root", s->root}});
            try {
                run(r, std::move(key), place->root);
            } catch (const RequestError& e) {
                r.fail(e.code, e.what());
            }
        });
}

void Languages::run(const Request& r, Key key, const std::string& root) {
    Child child(std::get<3>(key), std::get<2>(key));
    const std::string program = std::get<3>(key)[0];
    auto* s = new Server;
    s->self = this;
    s->id = "s" + std::to_string(next_++);
    s->key = std::move(key);
    s->root = root;
    s->forget = static_cast<std::uint64_t>(std::max(1, num(r.params, "forget", kForgetMs)));
    s->process.reset(new uv_process_t);
    s->process->data = s;
    int i = 0;
    for (auto* pipe : {&s->in, &s->out, &s->err}) {
        pipe->reset(new uv_pipe_t);
        uv_pipe_init(loop_, pipe->get(), 0);
        (*pipe)->data = s;
        child.connect(i++, pipe->get());
    }
    s->timer.reset(new uv_timer_t);
    uv_timer_init(loop_, s->timer.get());
    s->timer->data = s;
    child.options.exit_cb = [](uv_process_t* p, int64_t code, int signal) {
        auto* s = static_cast<Server*>(p->data);
        s->exited = true;
        s->code = signal ? 128 + signal : static_cast<int>(code);
        if (s->ending) return delete s;
        if (s->closed) return s->gone();
        s->after(kLingerMs, [](uv_timer_t* t) { static_cast<Server*>(t->data)->gone(); });
    };
    if (const int e = uv_spawn(loop_, s->process.get(), &child.options); e != 0) {
        delete s;
        throw RequestError("failed", say("无法运行 {}：{}", program, uv_strerror(e)));
    }
    servers_[s->id] = s;
    s->listen();
    uv_read_start(
        reinterpret_cast<uv_stream_t*>(s->err.get()),
        [](uv_handle_t*, size_t, uv_buf_t* b) {
            static char chunk[4096];  // 用完立即复制，因此可以共用
            *b = uv_buf_init(chunk, sizeof chunk);
        },
        [](uv_stream_t* e, ssize_t n, const uv_buf_t* b) {
            auto* s = static_cast<Server*>(e->data);
            if (n < 0) {
                uv_read_stop(e);
                return;
            }
            s->errors.append(b->base, static_cast<std::size_t>(n));
            if (s->errors.size() > 2 * kKeptErrors) s->errors.erase(0, s->errors.size() - kKeptErrors);
        });
    s->forgetLater();
    r.ok({{"server", s->id}, {"root", root}});
}

void Languages::Server::listen() {
    paused = false;
    uv_read_start(
        output(),
        [](uv_handle_t* h, size_t, uv_buf_t* b) {
            auto* s = static_cast<Server*>(h->data);
            *b = uv_buf_init(s->chunk, sizeof s->chunk);
        },
        [](uv_stream_t* o, ssize_t n, const uv_buf_t* b) {
            auto* s = static_cast<Server*>(o->data);
            if (n > 0) return s->received({b->base, static_cast<std::size_t>(n)});
            if (n == 0) return;
            uv_read_stop(o);
            s->closed = true;
            if (s->exited) s->gone();
        });
}

// 每条消息前面有几行说明，其中有它的长度
void Languages::Server::received(std::string_view more) {
    buffer += more;
    std::size_t at = 0;
    while (problem.empty()) {
        const std::size_t head = buffer.find("\r\n\r\n", at);
        if (head == std::string::npos) {
            if (buffer.size() - at > 4096) problem = say("它输出的不是语言服务器的消息");
            break;
        }
        std::size_t length = 0;
        for (std::size_t line = at; line < head;) {
            const std::size_t end = buffer.find("\r\n", line);
            constexpr std::string_view kName = "content-length:";
            std::string name = buffer.substr(line, kName.size());
            std::ranges::transform(name, name.begin(), [](unsigned char c) { return std::tolower(c); });
            if (name == kName) {
                std::size_t from = line + kName.size();
                while (from < end && buffer[from] == ' ') ++from;
                std::from_chars(buffer.data() + from, buffer.data() + end, length);
            }
            line = end + 2;
        }
        if (length == 0) problem = say("它输出的不是语言服务器的消息");
        if (length > kMaxMessage) problem = say("它的一条消息太长");
        if (!problem.empty() || buffer.size() - head - 4 < length) break;
        messages.push_back(buffer.substr(head + 4, length));
        waiting += length;
        at = head + 4 + length;
    }
    buffer.erase(0, at);
    if (!problem.empty()) {
        uv_read_stop(output());
        closed = true;
        return kill(SIGKILL);
    }
    if (reader && !messages.empty()) self->deliver(*this);
    if (waiting > kMaxWaiting) {
        uv_read_stop(output());
        paused = true;
    }
}

// 它自己结束了。留到有人来读取，这样能知道原因
void Languages::Server::gone() {
    uv_read_stop(output());
    finished = true;
    if (reader) return self->deliver(*this);
    forgetLater();
}

void Languages::send(const Request& r) {
    Server& s = find(r);
    if (s.exited) return r.ok();  // 读取时会知道
    struct Write {
        uv_write_t req;
        std::string data;
    };
    const std::string message = text(r.params, "message");
    auto* w = new Write{{}, "Content-Length: " + std::to_string(message.size()) + "\r\n\r\n" + message};
    w->req.data = w;
    uv_buf_t b = uv_buf_init(w->data.data(), static_cast<unsigned>(w->data.size()));
    // 写不进去说明它正在结束，由 exit_cb 处理
    if (uv_write(&w->req, reinterpret_cast<uv_stream_t*>(s.in.get()), &b, 1,
                 [](uv_write_t* q, int) { delete static_cast<Write*>(q->data); }) != 0)
        delete w;
    r.ok();
}

void Languages::read(const Request& r) {
    Server& s = find(r);
    if (s.reader) s.reader->ok({{"messages", Json::array()}});  // 同时只有一个，新的代替旧的
    s.reader = r;
    if (!s.messages.empty() || s.finished) return deliver(s);
    if (s.exited) return;  // gone 就会应答
    s.after(static_cast<std::uint64_t>(std::clamp(num(r.params, "wait", kWaitMs), 1, kWaitMs)), [](uv_timer_t* t) {
        auto* s = static_cast<Server*>(t->data);
        s->self->deliver(*s);
    });
}

// 把现有的消息交给正在等的读取。已经结束时说明原因，然后就没有它了
void Languages::deliver(Server& s) {
    const Request r = *std::exchange(s.reader, {});
    Json out = {{"messages", std::exchange(s.messages, {})}};
    s.waiting = 0;
    if (s.finished) {
        std::string why = s.problem.empty() ? s.errors : s.problem;
        while (!why.empty() && std::isspace(static_cast<unsigned char>(why.back()))) why.pop_back();
        out["ended"] = {{"code", s.code}, {"message", why}};
        r.ok(std::move(out));
        return end(s);
    }
    r.ok(std::move(out));
    if (!s.exited) s.forgetLater();
    if (s.paused) s.listen();
}

void Languages::end(Server& s) {
    servers_.erase(s.id);
    if (const auto reader = std::exchange(s.reader, {})) reader->fail("unknown", say("这个语言服务器已经结束"));
    if (s.exited) return delete &s;
    s.ending = true;
    uv_read_stop(s.output());
    s.kill(SIGTERM);
    s.after(kKillMs, [](uv_timer_t* t) { static_cast<Server*>(t->data)->kill(SIGKILL); });
}

}  // namespace cerdr
