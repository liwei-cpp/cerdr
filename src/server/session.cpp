#include "server/session.h"

#include <signal.h>
#include <termios.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <filesystem>
#include <fstream>

#include "common/process.h"
#include "common/say.h"

namespace cerdr {
namespace {

constexpr std::uint64_t kFrameMs = 8;            // 两次发送画面的最短间隔
constexpr std::uint64_t kSyncLimitMs = 150;      // 程序要求暂缓刷新时最多等待的时间
constexpr std::uint64_t kStartLimitMs = 10000;   // 启动程序最多等待的时间
constexpr std::uint64_t kCloseLimitMs = 3000;    // 关闭终端时，程序超过此时间不退出则强制结束
constexpr std::uint64_t kPromptCheckMs = 50;     // 查看 shell 有没有准备好的间隔
constexpr std::uint64_t kResumeLimitMs = 60000;  // 恢复的程序这么久没有再次报告，就当作没有恢复成功
constexpr std::size_t kBehindBytes = 256 << 10;  // 积压超过此值时跳过中间画面

}  // namespace

TerminalSize sizeFrom(const Json& m, TerminalSize s) {
    s.cols = std::clamp(num(m, "cols", s.cols), 2, 1000);
    s.rows = std::clamp(num(m, "rows", s.rows), 1, 1000);
    s.cellWidth = std::clamp(num(m, "cellWidth", s.cellWidth), 1, 1000);
    s.cellHeight = std::clamp(num(m, "cellHeight", s.cellHeight), 1, 1000);
    return s;
}

Session::Session(uv_loop_t* loop, Hub& hub, Files& files, TermAddr addr, Options options,
                 Started started)
    : loop_(loop), hub_(hub), files_(files), addr_(std::move(addr)), options_(std::move(options)),
      started_(std::move(started)), createdAt_(uv_now(loop)), pty_(openPty(options_.program)),
      terminal_(std::make_unique<Terminal>(options_.size, terminalEvents())),
      name_(cleanText(options_.name, 60)), folder_(options_.program.cwd), resume_(options_.resume),
      first_(options_.first), interrupted_(options_.interrupted) {
    terminal_->setColors(options_.colors);
    if (!options_.intro.empty()) terminal_->write(options_.intro);
    frameTimer_.reset(new uv_timer_t);
    uv_timer_init(loop_, frameTimer_.get());
    frameTimer_->data = this;
    startPoll_.reset(new uv_poll_t);
    uv_poll_init(loop_, startPoll_.get(), pty_.startFd);
    startPoll_->data = this;
    uv_poll_start(startPoll_.get(), UV_READABLE, [](uv_poll_t* p, int, int) {
        auto* self = static_cast<Session*>(p->data);
        self->startPoll_.reset();
        self->resolveStart(startError(self->pty_, self->options_.program));  // 之后对象可能已经删除
    });
}

Session::~Session() {
    startPoll_.reset();
    poll_.reset();
    if (pty_.startFd >= 0) ::close(pty_.startFd);
    if (pty_.fd >= 0) ::close(pty_.fd);
}

bool Session::resolveStart(const std::string& error) {
    if (error.empty()) {
        poll_.reset(new uv_poll_t);
        uv_poll_init(loop_, poll_.get(), pty_.fd);
        poll_->data = this;
        updatePoll();
        git_ = files_.git(folder_);
        updateProgram();
        if (!first_.empty()) {
            outputAt_ = now();
            firstTimer_.reset(new uv_timer_t);
            uv_timer_init(loop_, firstTimer_.get());
            firstTimer_->data = this;
            uv_timer_start(firstTimer_.get(), [](uv_timer_t* t) { static_cast<Session*>(t->data)->typeFirst(); },
                           kPromptCheckMs, kPromptCheckMs);
        }
    }
    const Started started = std::exchange(started_, nullptr);
    started(error);
    return error.empty();
}

Terminal::Events Session::terminalEvents() {
    Terminal::Events e;
    e.reply = [this](std::string_view d) { toProgram(d); };
    e.infoChanged = [this] { infoChanged_ = true; };
    e.bell = [this] {
        noticed("");
        hub_.broadcast({{"t", "term.bell"}, {"term", addr_.str()}});
    };
    e.clipboard = [this](std::string_view d) {
        const Json m{{"t", "clipboard.write"}, {"term", addr_.str()}, {"text", d}};
        for (const auto& [serial, v] : viewers_)
            if (Connection* c = hub_.client(serial)) c->send(m);
    };
    e.status = [this](StatusReport r) {
        speaksStatus_ = true;
        reported(std::move(r));
    };
    e.progress = [this](StatusReport r) {
        if (!speaksStatus_) reported(std::move(r));
    };
    e.notify = [this](std::string_view title, std::string_view body) {
        std::string t = cleanText(title);
        if (!title.empty() && !body.empty()) t += sayText("：");
        noticed(t + cleanText(body));
    };
    e.promptStart = [this] {
        speaksStatus_ = false;
        status_.programEnded(now());
        infoChanged_ = true;
    };
    return e;
}

// ---- 信息、状态和通知 ----

Json Session::describe() const {
    Json d{{"term", addr_.str()},
           {"name", name_},
           {"title", cleanTitle(terminal_->title())},
           {"cwd", folder_},
           {"branch", git_.branch},
           {"project", git_.project},
           {"repo", git_.repo},
           {"command", options_.command},
           {"program", program_ ? Json(*program_) : Json()},
           {"cols", terminal_->size().cols},
           {"rows", terminal_->size().rows},
           {"resume", resume_},
           {"agent", agent_},
           {"status", nullptr},
           {"notice", nullptr}};
    // 各台机器的时钟可能不同，因此给出经过的毫秒数而不是时刻
    const auto st = status_.summary();
    if (interrupted_ && (!st || st->report.state == ProgramState::Idle))
        d["status"] = {{"state", "interrupted"}, {"kind", ""}, {"message", say("上次停止时没有做完")}, {"title", ""},
                       {"app", ""}, {"progress", -1}, {"age", now() - createdAt_}};
    else if (st)
        d["status"] = {{"state", stateName(st->report.state)}, {"kind", st->report.kind},
                       {"message", st->report.message},        {"title", st->report.title},
                       {"app", st->report.app},                {"progress", st->report.progress},
                       {"age", now() - st->since}};
    if (notice_) d["notice"] = {{"text", notice_->text}, {"age", now() - notice_->at}};
    if (exitCode_) d["exit"] = *exitCode_;
    return d;
}

void Session::publish() {
    infoChanged_ = false;
    Json d = describe();
    Json same = d;
    for (const char* k : {"status", "notice"})
        if (same[k].is_object()) same[k].erase("age");
    if (same == published_) return;
    published_ = std::move(same);
    d["t"] = "term.info";
    hub_.broadcast(d);
}

void Session::reported(StatusReport r) {
    if (r.state != ProgramState::Clear) {
        reporter_ = ::tcgetpgrp(pty_.fd);
        notice_.reset();  // 报告比之前的通知更准确
    }
    if (r.state == ProgramState::Working) interrupted_ = false;
    status_.apply(std::move(r), now());
    if (!focused_.empty()) status_.markSeen(now());
    infoChanged_ = true;
}

// 关闭终端时会不会结束正在运行的程序。shell 启动的程序有自己的进程组；没有 shell 时，程序就是终端的主进程
void Session::updateProgram() {
    front_ = ::tcgetpgrp(pty_.fd);
    const bool main = front_ <= 0 || front_ == pty_.pid;
    std::optional<std::string> program;
    if (!main || !options_.program.argv.empty()) {
        std::string name;
        if (!main) {
            std::ifstream comm("/proc/" + std::to_string(front_) + "/comm");
            std::getline(comm, name);
        }
        // 前台的第一个进程可能已经结束，例如管道中靠前的程序
        if (name.empty()) name = options_.command.substr(0, options_.command.find(' '));
        program = cleanText(name, 40);
    }
    if (program == program_) return;
    program_ = std::move(program);
    infoChanged_ = true;
}

// 等 shell 准备好再输入。太早时会显示两遍，或者被启动脚本中的程序读走，例如 fastfetch 显示图片之前要询问终端的尺寸。
// shell 开始编辑命令时会关闭终端自己的行编辑，但这些程序也会，因此还要看 shell 是不是正在运行它们
void Session::typeFirst() {
    if (eof_) first_.clear();
    if (first_.empty()) return firstTimer_.reset();
    termios mode{};
    const bool editing = ::tcgetattr(pty_.fd, &mode) == 0 && !(mode.c_lflag & ICANON);
    const bool idle = ::tcgetpgrp(pty_.fd) == pty_.pid && !startingUp(pty_.pid);
    // 有的 shell 不编辑命令；启动脚本可能留下一直在后台运行的程序。这时只能看它有没有安静下来
    const std::uint64_t quiet = !idle ? 10000 : editing ? 100 : 3000;
    if (now() - outputAt_ < quiet) return;
    toProgram(std::exchange(first_, {}) + "\r");
}

// 用户已经在用这个终端，不再代为输入，也不必再提醒
void Session::userTyped() {
    first_.clear();
    interrupted_ = false;
}

void Session::setResume(pid_t program, Json how) {
    if (program != resumer_) agent_ = nullptr;
    resumer_ = program;
    resume_ = std::move(how);
    publish();
}

bool Session::setAgent(pid_t program, Json about) {
    if (program != resumer_) return false;
    agent_ = std::move(about);
    publish();
    return true;
}

void Session::checkResume() {
    if (resume_.is_null()) return;
    if (resumer_ ? terminalOf(resumer_) == terminalOf(pty_.pid) : now() - createdAt_ < kResumeLimitMs) return;
    resumer_ = 0;
    resume_ = agent_ = nullptr;
    interrupted_ = false;
}

void Session::noticed(std::string text) {
    if (speaksStatus_ || !focused_.empty()) return;
    if (text.empty() && notice_) return;  // 响铃不覆盖已有的文字
    notice_ = {std::move(text), now()};
    infoChanged_ = true;
}

void Session::setFocus(const Connection& c, bool focused) {
    if (!focused) {
        focused_.erase(c.serial);
        return;
    }
    focused_.insert(c.serial);
    status_.markSeen(now());
    notice_.reset();
    publish();
}

void Session::rename(const std::string& name) {
    name_ = cleanText(name, 60);
    publish();
}

void Session::setGit(const std::string& folder, const GitPlace& git) {
    if (folder != folder_ || ended() || starting()) return;
    git_ = git;
    publish();
}

void Session::setColors(const TerminalColors& colors) {
    toProgram(terminal_->setColors(colors));
    schedule();
}

void Session::tick() {
    if (ended()) return;
    if (starting()) {
        if (now() - createdAt_ < kStartLimitMs) return;
        ::kill(pty_.pid, SIGKILL);
        startPoll_.reset();
        resolveStart(say("启动超时，目录可能没有响应：{}", folder_));  // 之后对象已经删除
        return;
    }
    if (closingAt_ && now() - closingAt_ > kCloseLimitMs) signal(SIGKILL);
    // 报告状态的程序已经结束，例如用户退出了 agent，回到 shell
    if (reporter_ > 0 && ::kill(-reporter_, 0) != 0 && errno == ESRCH) {
        reporter_ = 0;
        speaksStatus_ = false;
        status_.programEnded(now());
    }
    // /proc 中的内容由内核直接给出，不会等待磁盘或网络
    const auto folderOf = [](pid_t pid) {
        std::error_code ec;
        return std::filesystem::read_symlink("/proc/" + std::to_string(pid) + "/cwd", ec).string();
    };
    std::string folder = folderOf(::tcgetpgrp(pty_.fd));
    if (folder.empty()) folder = folderOf(pty_.pid);
    if (!folder.empty()) folder_ = folder;
    git_ = files_.git(folder_);
    updateProgram();
    checkResume();
    publish();
}

// ---- 程序的结束 ----

void Session::close() {
    if (!closingAt_) closingAt_ = std::max<std::uint64_t>(1, now());
    signal(SIGHUP);
}

// shell 启动的程序有自己的进程组，因此前台程序和 shell 都要通知
void Session::signal(int number) {
    if (ended()) return;
    const pid_t front = ::tcgetpgrp(pty_.fd);
    if (front > 0 && front != pty_.pid) ::kill(-front, number);
    ::kill(-pty_.pid, number);
}

std::optional<bool> Session::processExited(int code) {
    if (starting()) {
        startPoll_.reset();
        if (!resolveStart(startError(pty_, options_.program))) return {};
    }
    if (!eof_) onIo(UV_READABLE);  // 取出最后的输出
    if (terminal_->refresh()) sendScreens();
    poll_.reset();
    ::close(pty_.fd);
    pty_.fd = -1;
    eof_ = true;
    // 普通终端随 shell 结束；专门运行的命令出错时，留下画面供用户查看原因。
    // 用户自己按 Ctrl+C 结束的不算出错
    if (code == 0 || code == 128 + SIGINT || !options_.keepOnFailure || closingAt_) return false;
    exitCode_ = code;
    program_.reset();
    status_.programEnded(now());
    speaksStatus_ = false;
    noticed(say("程序已结束，代码 {}", code));
    return true;
}

// ---- 窗口 ----

void Session::attach(Connection& c, const Json& size, bool focused) {
    viewers_[c.serial] = {sizeFrom(size, terminal_->size())};
    useSizeOf(c);
    if (!focused) return;
    operatedAt_ = now();
    setFocus(c, true);
}

void Session::detach(const Connection& c) {
    viewers_.erase(c.serial);
    focused_.erase(c.serial);
}

void Session::drained(Connection& c) {
    if (const auto it = viewers_.find(c.serial); it != viewers_.end() && it->second.behind)
        sendScreen(c, it->second);
}

void Session::showNow(Connection& c) {
    terminal_->refresh();
    if (const auto it = viewers_.find(c.serial); it != viewers_.end()) sendScreen(c, it->second);
}

void Session::useSizeOf(const Connection& c) {
    const auto it = viewers_.find(c.serial);
    if (it == viewers_.end() || it->second.size == terminal_->size()) return;
    const TerminalSize& z = it->second.size;
    terminal_->resize(z);
    if (!ended()) resizePty(pty_.fd, z.cols, z.rows, z.cols * z.cellWidth, z.rows * z.cellHeight);
    schedule();
}

void Session::input(Connection& c, const std::string& type, const Json& m) {
    Terminal& term = *terminal_;
    if (type != "resize") operatedAt_ = now();
    if (type == "resize") {
        if (const auto it = viewers_.find(c.serial); it != viewers_.end())
            it->second.size = sizeFrom(m, it->second.size);
        useSizeOf(c);
    } else if (type == "key") {
        useSizeOf(c);
        const std::string bytes = term.encodeKey(
            {text(m, "key"), text(m, "text"), text(m, "action", "press"), num(m, "mods", 0),
             static_cast<std::uint32_t>(std::max(0, num(m, "base", 0)))});
        if (!bytes.empty()) {
            userTyped();
            term.selectClear();
            term.scrollToBottom();
            toProgram(bytes);
        }
    } else if (type == "text") {
        // 输入法、听写提交的文字，不是按键
        userTyped();
        useSizeOf(c);
        term.selectClear();
        term.scrollToBottom();
        toProgram(text(m, "text"));
    } else if (type == "paste") {
        userTyped();
        useSizeOf(c);
        term.scrollToBottom();
        toProgram(term.encodePaste(text(m, "text")));
    } else if (type == "focus") {
        const bool focused = flag(m, "focused");
        setFocus(c, focused);
        toProgram(term.encodeFocus(focused));
    } else if (type == "mouse") {
        toProgram(term.encodeMouse(text(m, "action"), num(m, "button", 0), num(m, "mods", 0),
                                   real(m, "x", 0), real(m, "y", 0)));
    } else if (type == "wheel") {
        toProgram(term.wheel(num(m, "lines", 0), num(m, "mods", 0), real(m, "x", 0), real(m, "y", 0)));
    } else if (type == "scroll") {
        if (m.contains("to"))
            term.scrollTo(num(m, "to", 0));
        else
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
    schedule();
}

// ---- 终端与程序之间的数据 ----

void Session::toProgram(std::string_view data) {
    if (data.empty() || eof_) return;
    outgoing_ += data;
    flushProgram();
}

void Session::flushProgram() {
    while (!outgoing_.empty()) {
        const ssize_t n = ::write(pty_.fd, outgoing_.data(), outgoing_.size());
        if (n > 0) {
            outgoing_.erase(0, static_cast<std::size_t>(n));
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            if (errno != EAGAIN) outgoing_.clear();
            break;
        }
    }
    updatePoll();
}

void Session::updatePoll() {
    if (!poll_) return;
    if (eof_) {
        uv_poll_stop(poll_.get());
        return;
    }
    uv_poll_start(poll_.get(), UV_READABLE | (outgoing_.empty() ? 0 : UV_WRITABLE),
                  [](uv_poll_t* p, int, int events) { static_cast<Session*>(p->data)->onIo(events); });
}

void Session::onIo(int events) {
    if (events & UV_WRITABLE) flushProgram();
    // 每次最多读取一定数量，避免大量输出时其它终端和窗口得不到处理
    char buf[65536];
    for (int i = 0; i < 8; ++i) {
        const ssize_t n = ::read(pty_.fd, buf, sizeof buf);
        if (n > 0) {
            outputAt_ = now();
            terminal_->write({buf, static_cast<std::size_t>(n)});
            schedule();
            continue;
        }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) break;
        eof_ = true;  // 程序已关闭终端
        updatePoll();
        break;
    }
}

// ---- 画面 ----

void Session::schedule() {
    if (uv_is_active(reinterpret_cast<uv_handle_t*>(frameTimer_.get()))) return;
    const std::uint64_t since = now() - lastFlush_;
    uv_timer_start(
        frameTimer_.get(), [](uv_timer_t* t) { static_cast<Session*>(t->data)->flush(); },
        since >= kFrameMs ? 0 : kFrameMs - since, 0);
}

void Session::flush() {
    // 程序正在绘制一整幅画面，等它画完再发送，避免闪烁
    if (terminal_->modeEnabled(GHOSTTY_MODE_SYNC_OUTPUT)) {
        if (heldSince_ == 0) heldSince_ = now();
        if (now() - heldSince_ < kSyncLimitMs) {
            lastFlush_ = now();
            return schedule();
        }
    }
    heldSince_ = 0;
    lastFlush_ = now();
    if (pty_.fd >= 0 && ::tcgetpgrp(pty_.fd) != front_) updateProgram();
    if (infoChanged_) publish();
    if (terminal_->refresh()) sendScreens();
}

void Session::sendScreens() {
    for (auto& [serial, v] : viewers_)
        if (Connection* c = hub_.client(serial)) sendScreen(*c, v);
}

void Session::sendScreen(Connection& c, Viewer& v) {
    if (c.queued() > kBehindBytes) {
        v.behind = true;  // 等积压发完后直接发送最新画面
        return;
    }
    v.behind = false;
    const Terminal& t = *terminal_;
    if (!v.full && v.version == t.version() && v.headVersion == t.headVersion()) return;
    std::string line = "{\"t\":\"term.screen\",\"term\":\"" + addr_.str() + "\",\"full\":" +
                       (v.full ? "true" : "false") + ',' + t.head() + ",\"lines\":[";
    bool first = true;
    for (const auto& l : t.lines()) {
        if (!v.full && l.version <= v.version) continue;
        if (!first) line += ',';
        first = false;
        line += l.json;
    }
    line += "]}";
    v.full = false;
    v.version = t.version();
    v.headVersion = t.headVersion();
    c.sendLine(std::move(line));
}

}  // namespace cerdr
