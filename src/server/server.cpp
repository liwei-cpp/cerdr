#include "server/server.h"

#include <fcntl.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <stdexcept>

#include "common/paths.h"
#include "common/protocol.h"
#include "server/git_branch.h"

namespace cerdr {
namespace {

constexpr std::uint64_t kFrameMs = 8;         // 两次发送画面的最短间隔
constexpr std::uint64_t kSyncLimitMs = 150;   // 程序要求暂缓刷新时最多等待的时间
constexpr std::uint64_t kTickMs = 1000;       // 检查目录、分支和程序是否结束的间隔
constexpr std::uint64_t kCloseLimitMs = 3000;  // 关闭终端时，程序超过此时间不退出则强制结束
constexpr std::size_t kBehindBytes = 256 << 10;  // 积压超过此值时跳过中间画面

struct RequestError : std::runtime_error {
    std::string code;
    RequestError(std::string c, const std::string& m) : std::runtime_error(m), code(std::move(c)) {}
};

// 字段缺失或类型不符时使用默认值；不认识的字段自然被忽略
int num(const Json& m, const char* k, int d) {
    const auto it = m.find(k);
    return it != m.end() && it->is_number() ? static_cast<int>(it->get<double>()) : d;
}
double real(const Json& m, const char* k, double d) {
    const auto it = m.find(k);
    return it != m.end() && it->is_number() ? it->get<double>() : d;
}
std::string text(const Json& m, const char* k, std::string d = {}) {
    const auto it = m.find(k);
    return it != m.end() && it->is_string() ? it->get<std::string>() : d;
}

TerminalSize sizeFrom(const Json& m, TerminalSize s) {
    s.cols = std::clamp(num(m, "cols", s.cols), 2, 1000);
    s.rows = std::clamp(num(m, "rows", s.rows), 1, 1000);
    s.cellWidth = std::clamp(num(m, "cellWidth", s.cellWidth), 1, 1000);
    s.cellHeight = std::clamp(num(m, "cellHeight", s.cellHeight), 1, 1000);
    return s;
}

// 把消息中的终端地址改为指定机器，用于转发
void renameMachine(Json& m, const std::string& machine) {
    const auto rename = [&](Json& holder) {
        const auto it = holder.find("term");
        if (it == holder.end() || !it->is_string()) return;
        if (const auto a = TermAddr::parse(it->get_ref<const std::string&>()))
            *it = a->on(machine).str();
    };
    if (!m.is_object()) return;
    rename(m);
    if (const auto a = TermAddr::parse(text(m, "current")); a && a->isLocal())
        m["current"] = a->on(machine).str();
    if (const auto it = m.find("terms"); it != m.end() && it->is_array())
        for (Json& t : *it)
            if (t.is_object()) rename(t);
}

}  // namespace

struct Server::Session {
    explicit Session(TermAddr a) : addr(std::move(a)) {}

    TermAddr addr;
    std::unique_ptr<Terminal> term;
    Pty pty;
    uv_poll_t* poll = nullptr;
    uv_timer_t* timer = nullptr;
    std::string outgoing;  // 等待写给程序的数据
    std::string command;
    std::uint64_t lastFlush = 0, heldSince = 0;
    bool eof = false, infoChanged = false;

    std::string name;            // 用户起的名字
    std::string folder, branch;  // 前台程序所在的目录及其 git 分支
    StatusBook status;
    bool speaksStatus = false;  // 程序会主动报告状态，不再参考响铃等间接信号
    pid_t reporter = 0;         // 报告状态的进程组
    struct Notice {
        std::string text;
        std::uint64_t at;
    };
    std::optional<Notice> notice;     // 用户还没有看到的通知
    std::set<std::uint64_t> focused;  // 用户正在其中查看此终端的窗口
    bool keepOnFailure = false;       // 出错退出时保留画面，供用户查看原因
    std::optional<int> exitCode;      // 有值表示程序已结束，只保留画面
    std::uint64_t closingAt = 0;
    Json published;
    std::map<std::uint64_t, Attachment> attached;
};

struct Server::Machine {
    MachineSpec spec;
    Server* server = nullptr;
    Connection* link = nullptr;
    uv_process_t* process = nullptr;
    std::uint64_t nextId = 1;
    struct Pending {
        std::uint64_t client;
        Json id;
        bool attach;  // 新建并接上：应答时才知道地址
    };
    std::map<std::uint64_t, Pending> pending;
    std::map<std::string, std::set<std::uint64_t>> attached;  // 地址 → 正在显示它的窗口
};

Server::Server(std::string dir, std::vector<MachineSpec> machines) : dir_(std::move(dir)) {
    uv_loop_init(&loop_);
    loop_.data = this;
    for (auto& spec : machines) {
        auto m = std::make_unique<Machine>();
        m->spec = std::move(spec);
        m->server = this;
        machines_.emplace(m->spec.name, std::move(m));
    }
}

Server::~Server() {
    if (lockFd_ >= 0) ::close(lockFd_);
}

bool Server::run() {
    ensurePrivateDir(dir_);
    // 锁随进程结束自动释放，因此留下的旧套接字可以放心删除
    lockFd_ = ::open((dir_ + "/server.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lockFd_ < 0) throw std::runtime_error("无法创建 " + dir_ + "/server.lock");
    if (::flock(lockFd_, LOCK_EX | LOCK_NB) != 0) return false;

    const std::string path = socketPath(dir_);
    ::unlink(path.c_str());
    uv_pipe_init(&loop_, &listener_, 0);
    listener_.data = this;
    if (const int r = uv_pipe_bind(&listener_, path.c_str()); r != 0)
        throw std::runtime_error("无法监听 " + path + "：" + uv_strerror(r));
    uv_listen(reinterpret_cast<uv_stream_t*>(&listener_), 64, [](uv_stream_t* s, int status) {
        auto* self = static_cast<Server*>(s->data);
        if (status < 0) return;
        auto* c = new Connection(&self->loop_, false,
                                 {[self](Connection& c, Json m) { self->onMessage(c, std::move(m)); },
                                  [self](Connection& c) { self->onClosed(c); },
                                  [self](Connection& c) { self->onDrained(c); }});
        c->serial = self->nextSerial_++;
        self->clients_[c->serial] = c;
        if (uv_accept(s, reinterpret_cast<uv_stream_t*>(c->input())) != 0) return c->close();
        c->start();
    });

    uv_signal_init(&loop_, &childSignal_);
    childSignal_.data = this;
    uv_signal_start(&childSignal_, [](uv_signal_t* s, int) { static_cast<Server*>(s->data)->reap(); },
                    SIGCHLD);
    for (auto [handle, sig] : {std::pair{&termSignal_, SIGTERM}, std::pair{&intSignal_, SIGINT}}) {
        uv_signal_init(&loop_, handle);
        handle->data = this;
        uv_signal_start(handle, [](uv_signal_t* s, int) { uv_stop(s->loop); }, sig);
    }
    uv_timer_init(&loop_, &ticker_);
    ticker_.data = this;
    uv_timer_start(&ticker_, [](uv_timer_t* t) { static_cast<Server*>(t->data)->tick(); }, kTickMs,
                   kTickMs);
    uv_run(&loop_, UV_RUN_DEFAULT);

    for (auto& [id, s] : sessions_)
        if (!s->exitCode) signalPrograms(*s, SIGHUP);
    for (auto& [name, m] : machines_)
        if (m->process) uv_process_kill(m->process, SIGTERM);
    ::unlink(path.c_str());
    return true;
}

// ---- 消息 ----

void Server::onMessage(Connection& c, Json m) {
    const std::string type = text(m, "t");
    if (!c.greeted) {
        if (type != "hello") return c.close();
        c.greeted = true;
        c.role = text(m, "role");
        c.send({{"t", "hello"},
                {"protocol", protocol::kVersion},
                {"server", "0.1.0"},
                {"caps", Json::array({"term", "status"})}});
        return;
    }
    if (type == "req") return request(c, m);
    if (type.starts_with("term.")) return input(c, m);
    // 其它类型来自更新的版本，忽略
}

void Server::request(Connection& c, const Json& m) {
    static const std::map<std::string, Handler> handlers{
        {"term.create", &Server::createTerm}, {"term.list", &Server::listTerms},
        {"term.attach", &Server::attachTerm}, {"term.detach", &Server::detachTerm},
        {"term.close", &Server::closeTerm},   {"term.copy", &Server::copyTerm},
        {"term.read", &Server::readTerm},     {"term.rename", &Server::renameTerm},
        {"server.stop", &Server::stopServer},
    };
    const Json id = m.contains("id") ? m["id"] : Json();
    const std::string method = text(m, "m");
    const Json params = m.contains("p") && m["p"].is_object() ? m["p"] : Json::object();
    Json reply{{"t", "res"}, {"id", id}};
    try {
        std::string machine = text(params, "machine", std::string(kLocalMachine));
        if (params.contains("term")) {
            const auto a = TermAddr::parse(text(params, "term"));
            if (!a) throw RequestError("bad_address", "终端地址应写作 机器/编号");
            machine = a->machine();
        }
        if (machine != kLocalMachine) {
            const auto it = machines_.find(machine);
            if (it == machines_.end())
                throw RequestError("unknown_machine", "没有名为 " + machine + " 的机器");
            return forward(c, *it->second, m);
        }
        const auto h = handlers.find(method);
        if (h == handlers.end()) throw RequestError("unknown_method", "不支持 " + method);
        Json result = Json::object();
        (this->*h->second)(c, params, result);
        reply["ok"] = std::move(result);
    } catch (const RequestError& e) {
        reply["err"] = {{"code", e.code}, {"message", e.what()}};
    } catch (const std::exception& e) {
        reply["err"] = {{"code", "failed"}, {"message", e.what()}};
    }
    c.send(reply);
    // 先应答，再发送第一帧画面
    const bool attached = method == "term.attach" ||
                          (method == "term.create" && params.value("attach", Json()) == true);
    if (attached && reply.contains("ok")) {
        Session& s = session(reply["ok"]);
        s.term->refresh();
        if (const auto it = s.attached.find(c.serial); it != s.attached.end())
            sendScreen(s, c, it->second);
    }
}

Server::Session& Server::session(const Json& p) {
    const auto a = TermAddr::parse(text(p, "term"));
    const auto it = a && a->isLocal() ? sessions_.find(a->id()) : sessions_.end();
    if (it == sessions_.end())
        throw RequestError("unknown_term", "没有终端 " + text(p, "term"));
    return *it->second;
}

Json Server::describe(const Session& s) const {
    const std::uint64_t now = uv_now(&loop_);
    Json d{{"term", s.addr.str()},
           {"name", s.name},
           {"title", cleanTitle(s.term->title())},
           {"cwd", s.folder},
           {"branch", s.branch},
           {"command", s.command},
           {"cols", s.term->size().cols},
           {"rows", s.term->size().rows},
           {"status", nullptr},
           {"notice", nullptr}};
    // 各台机器的时钟可能不同，因此给出经过的毫秒数而不是时刻
    if (const auto st = s.status.summary())
        d["status"] = {{"state", stateName(st->report.state)}, {"kind", st->report.kind},
                       {"message", st->report.message},        {"title", st->report.title},
                       {"app", st->report.app},                {"progress", st->report.progress},
                       {"age", now - st->since}};
    if (s.notice) d["notice"] = {{"text", s.notice->text}, {"age", now - s.notice->at}};
    if (s.exitCode) d["exit"] = *s.exitCode;
    return d;
}

void Server::publish(Session& s) {
    s.infoChanged = false;
    Json d = describe(s);
    Json same = d;
    for (const char* k : {"status", "notice"})
        if (same[k].is_object()) same[k].erase("age");
    if (same == s.published) return;
    s.published = std::move(same);
    d["t"] = "term.info";
    broadcast(d);
}

// ---- 状态和通知 ----

void Server::reported(Session& s, StatusReport r) {
    const std::uint64_t now = uv_now(&loop_);
    if (r.state != ProgramState::Clear) {
        s.reporter = ::tcgetpgrp(s.pty.fd);
        s.notice.reset();  // 报告比之前的通知更准确
    }
    s.status.apply(std::move(r), now);
    if (!s.focused.empty()) s.status.markSeen(now);
    s.infoChanged = true;
}

void Server::noticed(Session& s, std::string text) {
    if (s.speaksStatus || !s.focused.empty()) return;
    if (text.empty() && s.notice) return;  // 响铃不覆盖已有的文字
    s.notice = {std::move(text), uv_now(&loop_)};
    s.infoChanged = true;
}

void Server::setFocus(Session& s, Connection& c, bool focused) {
    if (!focused) {
        s.focused.erase(c.serial);
        return;
    }
    s.focused.insert(c.serial);
    s.status.markSeen(uv_now(&loop_));
    s.notice.reset();
    publish(s);
}

void Server::tick() {
    const std::uint64_t now = uv_now(&loop_);
    for (auto& [id, owned] : sessions_) {
        Session& s = *owned;
        if (s.exitCode) continue;
        if (s.closingAt && now - s.closingAt > kCloseLimitMs) signalPrograms(s, SIGKILL);
        // 报告状态的程序已经结束，例如用户退出了 agent，回到 shell
        if (s.reporter > 0 && ::kill(-s.reporter, 0) != 0 && errno == ESRCH) {
            s.reporter = 0;
            s.speaksStatus = false;
            s.status.programEnded(now);
        }
        std::error_code ec;
        const pid_t front = ::tcgetpgrp(s.pty.fd);
        auto cwd = std::filesystem::read_symlink("/proc/" + std::to_string(front) + "/cwd", ec);
        if (ec)
            cwd = std::filesystem::read_symlink("/proc/" + std::to_string(s.pty.pid) + "/cwd", ec);
        if (!ec) s.folder = cwd.string();
        s.branch = gitBranch(s.folder);
        publish(s);
    }
}

void Server::createTerm(Connection& c, const Json& p, Json& result) {
    const TermAddr addr(std::string(kLocalMachine), "t" + std::to_string(nextTerm_));
    PtySpec spec;
    if (const auto it = p.find("argv"); it != p.end() && it->is_array())
        for (const Json& a : *it)
            if (a.is_string()) spec.argv.push_back(a.get<std::string>());
    // command 是一行命令，通过用户的 shell 运行，因此能用到其中设置的 PATH
    const std::string command = text(p, "command");
    // 先清屏，去掉 shell 启动时显示的欢迎信息
    if (!command.empty())
        spec.argv = {userShell(), "-ic", "printf '\\033[H\\033[2J\\033[3J'\n" + command};
    spec.cwd = text(p, "cwd");
    if (const char* home = std::getenv("HOME")) {
        if (spec.cwd.empty() || spec.cwd == "~") spec.cwd = home;
        if (spec.cwd.starts_with("~/")) spec.cwd = home + spec.cwd.substr(1);
    }
    const TerminalSize size = sizeFrom(p, {});
    spec.cols = size.cols;
    spec.rows = size.rows;
    spec.env = {{"TERM", "xterm-256color"}, {"COLORTERM", "truecolor"},
                {"TERM_PROGRAM", "cerdr"},  {"TERM_PROGRAM_VERSION", "0.1.0"},
                {"CERDR_TERM", addr.str()}, {"CERDR_DIR", dir_}};

    auto owned = std::make_unique<Session>(addr);
    Session& s = *owned;
    s.term = std::make_unique<Terminal>(
        size, Terminal::Events{
                  [this, &s](std::string_view d) { toProgram(s, d); },
                  [&s] { s.infoChanged = true; },
                  [this, &s] {
                      noticed(s, "");
                      broadcast({{"t", "term.bell"}, {"term", s.addr.str()}});
                  },
                  [this, &s](std::string_view d) {
                      const Json m{{"t", "clipboard.write"}, {"term", s.addr.str()}, {"text", d}};
                      for (const auto& [serial, a] : s.attached) clients_.at(serial)->send(m);
                  },
                  [this, &s](StatusReport r) {
                      s.speaksStatus = true;
                      reported(s, std::move(r));
                  },
                  [this, &s](StatusReport r) { if (!s.speaksStatus) reported(s, std::move(r)); },
                  [this, &s](std::string_view title, std::string_view body) {
                      std::string t = cleanText(title);
                      if (!title.empty() && !body.empty()) t += "：";
                      noticed(s, t + cleanText(body));
                  },
                  [this, &s] {
                      s.speaksStatus = false;
                      s.status.programEnded(uv_now(&loop_));
                      s.infoChanged = true;
                  }});
    s.pty = openPty(spec);
    s.command = !command.empty() ? command : spec.argv.empty() ? "" : spec.argv[0];
    s.keepOnFailure = !spec.argv.empty();
    s.name = cleanText(text(p, "name"), 60);
    s.folder = spec.cwd;
    s.branch = gitBranch(s.folder);
    ++nextTerm_;

    s.poll = new uv_poll_t;
    s.poll->data = &s;
    uv_poll_init(&loop_, s.poll, s.pty.fd);
    s.timer = new uv_timer_t;
    s.timer->data = &s;
    uv_timer_init(&loop_, s.timer);
    sessions_[addr.id()] = std::move(owned);
    updatePoll(s);
    // 新建的同时接上，否则很快结束的程序可能来不及显示
    if (p.value("attach", Json()) == true) s.attached[c.serial].size = size;
    publish(s);
    result = describe(s);
}

void Server::listTerms(Connection&, const Json&, Json& result) {
    result["terms"] = Json::array();
    for (const auto& [id, s] : sessions_) result["terms"].push_back(describe(*s));
    result["current"] = lastFocused_;
}

void Server::attachTerm(Connection& c, const Json& p, Json& result) {
    Session& s = session(p);
    Attachment a;
    a.size = sizeFrom(p, s.term->size());
    s.attached[c.serial] = a;
    useSizeOf(s, c);
    if (p.value("focused", Json()) == true) {
        lastFocused_ = s.addr.str();
        setFocus(s, c, true);
    }
    result = describe(s);
}

void Server::detachTerm(Connection& c, const Json& p, Json&) {
    session(p).attached.erase(c.serial);
    session(p).focused.erase(c.serial);
}

void Server::closeTerm(Connection&, const Json& p, Json&) {
    Session& s = session(p);
    if (s.exitCode) return remove(s, *s.exitCode);
    if (!s.closingAt) s.closingAt = std::max<std::uint64_t>(1, uv_now(&loop_));
    signalPrograms(s, SIGHUP);
}

// shell 启动的程序有自己的进程组，因此前台程序和 shell 都要通知
void Server::signalPrograms(const Session& s, int signal) {
    const pid_t front = ::tcgetpgrp(s.pty.fd);
    if (front > 0 && front != s.pty.pid) ::kill(-front, signal);
    ::kill(-s.pty.pid, signal);
}

void Server::renameTerm(Connection&, const Json& p, Json& result) {
    Session& s = session(p);
    s.name = cleanText(text(p, "name"), 60);
    publish(s);
    result = describe(s);
}

void Server::copyTerm(Connection&, const Json& p, Json& result) {
    result["text"] = session(p).term->selectedText();
}

void Server::readTerm(Connection&, const Json& p, Json& result) {
    result["text"] = session(p).term->allText();
}

void Server::stopServer(Connection&, const Json&, Json&) {
    // 稍等片刻，让应答先发送出去
    auto* t = new uv_timer_t;
    uv_timer_init(&loop_, t);
    uv_timer_start(t, [](uv_timer_t* t) { uv_stop(t->loop); }, 50, 0);
}

void Server::input(Connection& c, const Json& m) {
    const auto a = TermAddr::parse(text(m, "term"));
    if (!a) return;
    if (text(m, "t") == "term.focus" && m.value("focused", Json()) == true) lastFocused_ = a->str();
    if (!a->isLocal()) {
        // 断线期间的输入直接丢弃，不能在重新连接后突然生效
        if (const auto it = machines_.find(a->machine()); it != machines_.end() && it->second->link)
            forward(c, *it->second, m);
        return;
    }
    const auto it = sessions_.find(a->id());
    if (it == sessions_.end()) return;  // 终端可能刚刚结束
    Session& s = *it->second;
    Terminal& term = *s.term;
    const std::string type = text(m, "t").substr(5);

    if (type == "resize") {
        if (const auto at = s.attached.find(c.serial); at != s.attached.end())
            at->second.size = sizeFrom(m, at->second.size);
        useSizeOf(s, c);
    } else if (type == "key") {
        useSizeOf(s, c);
        const std::string bytes = term.encodeKey(
            {text(m, "key"), text(m, "text"), text(m, "action", "press"), num(m, "mods", 0),
             static_cast<std::uint32_t>(std::max(0, num(m, "base", 0)))});
        if (!bytes.empty()) {
            term.selectClear();
            term.scrollToBottom();
            toProgram(s, bytes);
        }
    } else if (type == "text") {
        // 输入法、听写提交的文字，不是按键
        useSizeOf(s, c);
        term.selectClear();
        term.scrollToBottom();
        toProgram(s, text(m, "text"));
    } else if (type == "paste") {
        useSizeOf(s, c);
        term.scrollToBottom();
        toProgram(s, term.encodePaste(text(m, "text")));
    } else if (type == "focus") {
        const bool focused = m.value("focused", Json()) == true;
        setFocus(s, c, focused);
        toProgram(s, term.encodeFocus(focused));
    } else if (type == "mouse") {
        toProgram(s, term.encodeMouse(text(m, "action"), num(m, "button", 0), num(m, "mods", 0),
                                      real(m, "x", 0), real(m, "y", 0)));
    } else if (type == "wheel") {
        toProgram(s, term.wheel(num(m, "lines", 0), num(m, "mods", 0), real(m, "x", 0),
                                real(m, "y", 0)));
    } else if (type == "scroll") {
        term.scroll(std::clamp(num(m, "lines", 0), -1000000, 1000000));
    } else if (type == "select") {
        const std::string action = text(m, "action"), kind = text(m, "kind", "char");
        const int x = num(m, "x", 0), y = num(m, "y", 0);
        if (action == "start")
            term.selectStart(kind == "word"   ? Terminal::SelectKind::Word
                             : kind == "line" ? Terminal::SelectKind::Line
                                              : Terminal::SelectKind::Char,
                             x, y);
        else if (action == "extend")
            term.selectExtend(x, y);
        else if (action == "all")
            term.selectAll();
        else
            term.selectClear();
    } else {
        return;
    }
    schedule(s);
}

// 同一个终端可能显示在大小不同的窗口中，以正在操作的窗口为准
void Server::useSizeOf(Session& s, Connection& c) {
    const auto it = s.attached.find(c.serial);
    if (it == s.attached.end() || it->second.size == s.term->size()) return;
    const TerminalSize& z = it->second.size;
    s.term->resize(z);
    if (!s.exitCode) resizePty(s.pty.fd, z.cols, z.rows, z.cols * z.cellWidth, z.rows * z.cellHeight);
    schedule(s);
}

// ---- 终端与程序之间的数据 ----

void Server::toProgram(Session& s, std::string_view data) {
    if (data.empty() || s.eof) return;
    s.outgoing += data;
    flushProgram(s);
}

void Server::flushProgram(Session& s) {
    while (!s.outgoing.empty()) {
        const ssize_t n = ::write(s.pty.fd, s.outgoing.data(), s.outgoing.size());
        if (n > 0) {
            s.outgoing.erase(0, static_cast<std::size_t>(n));
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            if (errno != EAGAIN) s.outgoing.clear();
            break;
        }
    }
    updatePoll(s);
}

void Server::updatePoll(Session& s) {
    if (!s.poll) return;
    if (s.eof) {
        uv_poll_stop(s.poll);
        return;
    }
    uv_poll_start(s.poll, UV_READABLE | (s.outgoing.empty() ? 0 : UV_WRITABLE),
                  [](uv_poll_t* p, int, int events) {
                      auto* s = static_cast<Session*>(p->data);
                      static_cast<Server*>(p->loop->data)->onTerminalIo(*s, events);
                  });
}

void Server::onTerminalIo(Session& s, int events) {
    if (events & UV_WRITABLE) flushProgram(s);
    // 每次最多读取一定数量，避免大量输出时其它终端和窗口得不到处理
    char buf[65536];
    for (int i = 0; i < 8; ++i) {
        const ssize_t n = ::read(s.pty.fd, buf, sizeof buf);
        if (n > 0) {
            s.term->write({buf, static_cast<std::size_t>(n)});
            schedule(s);
            continue;
        }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) break;
        s.eof = true;  // 程序已关闭终端
        updatePoll(s);
        break;
    }
}

void Server::schedule(Session& s) {
    if (uv_is_active(reinterpret_cast<uv_handle_t*>(s.timer))) return;
    const std::uint64_t since = uv_now(&loop_) - s.lastFlush;
    uv_timer_start(
        s.timer,
        [](uv_timer_t* t) {
            static_cast<Server*>(t->loop->data)->flush(*static_cast<Session*>(t->data));
        },
        since >= kFrameMs ? 0 : kFrameMs - since, 0);
}

void Server::flush(Session& s) {
    const std::uint64_t now = uv_now(&loop_);
    // 程序正在绘制一整幅画面，等它画完再发送，避免闪烁
    if (s.term->modeEnabled(GHOSTTY_MODE_SYNC_OUTPUT)) {
        if (s.heldSince == 0) s.heldSince = now;
        if (now - s.heldSince < kSyncLimitMs) {
            s.lastFlush = now;
            return schedule(s);
        }
    }
    s.heldSince = 0;
    s.lastFlush = now;
    if (s.infoChanged) publish(s);
    if (!s.term->refresh()) return;
    for (auto& [serial, a] : s.attached) sendScreen(s, *clients_.at(serial), a);
}

void Server::sendScreen(Session& s, Connection& c, Attachment& a) {
    if (c.queued() > kBehindBytes) {
        a.behind = true;  // 等积压发完后直接发送最新画面
        return;
    }
    a.behind = false;
    const Terminal& t = *s.term;
    if (!a.full && a.version == t.version() && a.headVersion == t.headVersion()) return;
    std::string line = "{\"t\":\"term.screen\",\"term\":\"" + s.addr.str() + "\",\"full\":" +
                       (a.full ? "true" : "false") + ',' + t.head() + ",\"lines\":[";
    bool first = true;
    for (const auto& l : t.lines()) {
        if (!a.full && l.version <= a.version) continue;
        if (!first) line += ',';
        first = false;
        line += l.json;
    }
    line += "]}";
    a.full = false;
    a.version = t.version();
    a.headVersion = t.headVersion();
    c.sendLine(std::move(line));
}

void Server::onDrained(Connection& c) {
    for (auto& [id, s] : sessions_)
        if (const auto it = s->attached.find(c.serial); it != s->attached.end() && it->second.behind)
            sendScreen(*s, c, it->second);
}

void Server::broadcast(const Json& m) {
    for (const auto& [serial, c] : clients_)
        if (c->greeted) c->send(m);
}

void Server::onClosed(Connection& c) {
    clients_.erase(c.serial);
    for (auto& [id, s] : sessions_) {
        s->attached.erase(c.serial);
        s->focused.erase(c.serial);
    }
    for (auto& [name, m] : machines_) {
        for (auto it = m->attached.begin(); it != m->attached.end();) {
            it->second.erase(c.serial);
            if (!it->second.empty()) {
                ++it;
                continue;
            }
            if (m->link)
                m->link->send({{"t", "req"}, {"id", 0}, {"m", "term.detach"},
                               {"p", {{"term", TermAddr::parse(it->first)->on(kLocalMachine).str()}}}});
            it = m->attached.erase(it);
        }
    }
}

void Server::reap() {
    // 只等待自己创建的终端进程；连接其它机器的进程由 libuv 负责
    std::vector<std::pair<std::string, int>> done;
    for (auto& [id, s] : sessions_) {
        int status = 0;
        if (s->exitCode) continue;
        if (::waitpid(s->pty.pid, &status, WNOHANG) == s->pty.pid)
            done.emplace_back(id, WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status));
    }
    for (const auto& [id, code] : done) finish(*sessions_.at(id), code);
}

void Server::finish(Session& s, int code) {
    if (!s.eof) onTerminalIo(s, UV_READABLE);  // 取出最后的输出
    s.heldSince = 1;                           // 不再等待未完成的画面
    if (s.term->refresh())
        for (auto& [serial, a] : s.attached) sendScreen(s, *clients_.at(serial), a);
    uv_poll_stop(s.poll);
    uv_close(reinterpret_cast<uv_handle_t*>(s.poll),
             [](uv_handle_t* h) { delete reinterpret_cast<uv_poll_t*>(h); });
    s.poll = nullptr;
    ::close(s.pty.fd);
    s.pty.fd = -1;
    s.eof = true;
    // 普通终端随 shell 结束；专门运行的命令出错时，留下画面供用户查看原因。
    // 用户自己按 Ctrl+C 结束的不算出错
    if (code == 0 || code == 128 + SIGINT || !s.keepOnFailure || s.closingAt) return remove(s, code);
    s.exitCode = code;
    s.status.programEnded(uv_now(&loop_));
    s.speaksStatus = false;
    noticed(s, "程序已结束，代码 " + std::to_string(code));
    broadcast({{"t", "term.exit"}, {"term", s.addr.str()}, {"code", code}, {"kept", true}});
    publish(s);
}

void Server::remove(Session& s, int code) {
    const std::string term = s.addr.str(), id = s.addr.id();
    uv_close(reinterpret_cast<uv_handle_t*>(s.timer),
             [](uv_handle_t* h) { delete reinterpret_cast<uv_timer_t*>(h); });
    sessions_.erase(id);
    broadcast({{"t", "term.exit"}, {"term", term}, {"code", code}, {"kept", false}});
}

// ---- 其它机器 ----

void Server::connectMachine(Machine& m) {
    auto* link = new Connection(
        &loop_, true,
        {[this, &m](Connection&, Json msg) { fromMachine(m, std::move(msg)); },
         [this, &m](Connection& c) { if (m.link == &c) machineLost(m); }, nullptr});
    auto* process = new uv_process_t;
    process->data = &m;
    std::vector<char*> argv;
    for (auto& a : m.spec.argv) argv.push_back(a.data());
    argv.push_back(nullptr);
    uv_stdio_container_t io[3];
    io[0].flags = static_cast<uv_stdio_flags>(UV_CREATE_PIPE | UV_READABLE_PIPE);
    io[0].data.stream = reinterpret_cast<uv_stream_t*>(link->output());
    io[1].flags = static_cast<uv_stdio_flags>(UV_CREATE_PIPE | UV_WRITABLE_PIPE);
    io[1].data.stream = reinterpret_cast<uv_stream_t*>(link->input());
    io[2].flags = UV_INHERIT_FD;
    io[2].data.fd = 2;
    uv_process_options_t o{};
    o.file = argv[0];
    o.args = argv.data();
    o.stdio = io;
    o.stdio_count = 3;
    o.exit_cb = [](uv_process_t* p, int64_t, int) {
        auto* m = static_cast<Machine*>(p->data);
        if (m->process == p) m->process = nullptr;
        uv_close(reinterpret_cast<uv_handle_t*>(p),
                 [](uv_handle_t* h) { delete reinterpret_cast<uv_process_t*>(h); });
    };
    if (const int r = uv_spawn(&loop_, process, &o); r != 0) {
        uv_close(reinterpret_cast<uv_handle_t*>(process),
                 [](uv_handle_t* h) { delete reinterpret_cast<uv_process_t*>(h); });
        link->close();
        throw RequestError("machine_offline", "无法连接 " + m.spec.name + "：" + uv_strerror(r));
    }
    m.process = process;
    m.link = link;
    link->start();
    link->send({{"t", "hello"}, {"protocol", protocol::kVersion}, {"role", "server"},
                {"caps", Json::array({"term", "status"})}});
}

void Server::forward(Connection& c, Machine& m, Json msg) {
    if (!m.link) connectMachine(m);
    if (text(msg, "t") != "req") {
        renameMachine(msg, std::string(kLocalMachine));
        return m.link->send(msg);
    }
    Json& p = msg["p"];
    const std::string method = text(msg, "m"), term = text(p, "term");
    p.erase("machine");
    renameMachine(p, std::string(kLocalMachine));
    if (method == "term.attach") {
        m.attached[term].insert(c.serial);
        if (p.value("focused", Json()) == true) lastFocused_ = term;
    }
    if (method == "term.detach") {
        auto& set = m.attached[term];
        set.erase(c.serial);
        if (!set.empty())  // 还有其它窗口在显示它
            return c.send({{"t", "res"}, {"id", msg["id"]}, {"ok", Json::object()}});
        m.attached.erase(term);
    }
    const std::uint64_t id = m.nextId++;
    m.pending[id] = {c.serial, msg.contains("id") ? msg["id"] : Json(),
                     method == "term.create" && p.value("attach", Json()) == true};
    msg["id"] = id;
    m.link->send(msg);
}

// 其它机器只能发来应答和下列事件，不能要求本机做任何事（docs/architecture.md 第 8 节）
void Server::fromMachine(Machine& m, Json msg) {
    const std::string type = text(msg, "t");
    if (type == "res") {
        if (!msg.contains("id") || !msg["id"].is_number_unsigned()) return;
        const auto it = m.pending.find(msg["id"].get<std::uint64_t>());
        if (it == m.pending.end()) return;
        const auto client = clients_.find(it->second.client);
        const bool attach = it->second.attach;
        msg["id"] = it->second.id;
        m.pending.erase(it);
        if (msg.contains("ok")) {
            renameMachine(msg["ok"], m.spec.name);
            if (attach && client != clients_.end())
                m.attached[text(msg["ok"], "term")].insert(client->first);
        }
        if (client != clients_.end()) client->second->send(msg);
        return;
    }
    static const std::set<std::string> toViewers{"term.screen", "clipboard.write"};
    static const std::set<std::string> toAll{"term.info", "term.exit", "term.bell"};
    if (!toViewers.contains(type) && !toAll.contains(type)) return;
    renameMachine(msg, m.spec.name);
    if (toAll.contains(type)) {
        if (type == "term.exit" && msg.value("kept", Json()) != true)
            m.attached.erase(text(msg, "term"));
        return broadcast(msg);
    }
    const auto it = m.attached.find(text(msg, "term"));
    if (it == m.attached.end()) return;
    for (const std::uint64_t serial : it->second)
        if (const auto c = clients_.find(serial); c != clients_.end()) c->second->send(msg);
}

void Server::machineLost(Machine& m) {
    m.link = nullptr;
    for (const auto& [id, p] : m.pending)
        if (const auto c = clients_.find(p.client); c != clients_.end())
            c->second->send({{"t", "res"}, {"id", p.id},
                             {"err", {{"code", "machine_offline"},
                                      {"message", "与 " + m.spec.name + " 的连接已断开"}}}});
    m.pending.clear();
    m.attached.clear();
    broadcast({{"t", "machine.offline"}, {"machine", m.spec.name}});
}

}  // namespace cerdr
