#include "server/terminals.h"

#include <signal.h>
#include <sys/wait.h>

#include <cstdlib>

#include "common/paths.h"
#include "common/process.h"
#include "common/say.h"
#include "server/resume.h"
#include "server/themes.h"

namespace cerdr {
namespace {

constexpr std::uint64_t kTickMs = 1000;  // 检查目录、分支和程序是否结束的间隔

// 终端里的 agent 和脚本可以直接运行 cerdr 命令。放在最后，不影响用户已有的程序
std::string pathWithCli() {
    const std::string cli = siblingProgram("cerdr"), folder = cli.substr(0, cli.find_last_of('/') + 1);
    const char* path = std::getenv("PATH");
    const std::string old = path ? path : "/usr/local/bin:/usr/bin:/bin";
    if (folder.empty()) return old;
    const std::string own = folder.substr(0, folder.size() - 1);
    return (":" + old + ":").find(":" + own + ":") == std::string::npos ? old + ":" + own : old;
}

int codeOf(int status) { return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status); }

}  // namespace

Terminals::Terminals(uv_loop_t* loop, Hub& hub, Files& files, std::string dir)
    : loop_(loop), hub_(hub), files_(files), dir_(std::move(dir)) {
    hub.onRequest("term.create", [this](const Request& r) { create(r); });
    hub.onRequest("term.list", [this](const Request& r) {
        Json terms = Json::array();
        for (const auto& [id, s] : sessions_)
            if (!s->starting()) terms.push_back(s->describe());
        r.ok({{"terms", terms}, {"current", current_}});
    });
    hub.onRequest("term.attach", [this](const Request& r) {
        Session& s = find(r.params);
        const bool focused = flag(r.params, "focused");
        if (focused) current_ = s.addr().str();
        s.attach(*r.client(), r.params, focused);
        r.ok(s.describe());
        s.showNow(*r.client());
    });
    hub.onRequest("term.detach", [this](const Request& r) {
        find(r.params).detach(*r.client());
        r.ok();
    });
    hub.onRequest("term.close", [this](const Request& r) {
        Session& s = find(r.params);
        if (s.ended())
            remove(s.addr().id(), s.exitCode());
        else
            s.close();
        r.ok();
    });
    // 由连接到这台机器的后台程序告诉它
    hub.onRequest("term.colors", [this](const Request& r) {
        setColors(terminalColorsOf(r.params));
        r.ok();
    });
    hub.onRequest("term.owns", [this](const Request& r) { r.ok({{"owns", owns(r.params)}}); });
    hub.onRequest("term.resume", [this](const Request& r) {
        Session& s = find(r.params);
        const pid_t program = num(r.params, "pid", 0);
        // 环境变量会被继承，要核对它真的在这个终端里
        const std::uint64_t terminal = program > 0 ? terminalOf(program) : 0;
        if (!terminal || s.ended() || terminalOf(s.pid()) != terminal)
            throw RequestError("bad_request", say("这个程序不在终端 {} 里", text(r.params, "term")));
        s.setResume(program, resumeFrom(r.params));
        r.ok();
    });
    hub.onRequest("term.agent", [this](const Request& r) {
        Json about{{"model", cleanText(text(r.params, "model"), 60)}, {"effort", cleanText(text(r.params, "effort"), 20)}, {"used", nullptr}};
        if (const auto it = r.params.find("used"); it != r.params.end() && it->is_number_unsigned()) about["used"] = *it;
        Session& s = find(r.params);
        const pid_t program = num(r.params, "pid", 0);
        if (program <= 0 || s.ended() || !s.setAgent(program, std::move(about)))
            throw RequestError("bad_request", say("这个程序还没有用 term.resume 说明自己在终端 {} 里", text(r.params, "term")));
        r.ok();
    });
    // 其中的程序说明它使用了一个 git worktree，而这个终端没有进入，例如交给子 agent 的。由工作区记录
    hub.onRequest("term.worktree", [this](const Request& r) {
        const std::string path = text(r.params, "path"), project = text(r.params, "project");
        if (!owns(r.params)) throw RequestError("bad_request", say("这个程序不在终端 {} 里", text(r.params, "term")));
        if (!path.starts_with('/') || !project.starts_with('/')) throw RequestError("bad_request", say("path 和 project 应为绝对路径"));
        hub_.broadcast({{"t", "term.worktree"}, {"term", find(r.params).addr().str()}, {"path", path}, {"project", project}});
        r.ok();
    });
    hub.onRequest("term.rename", [this](const Request& r) {
        Session& s = find(r.params);
        s.rename(text(r.params, "name"));
        r.ok(s.describe());
    });
    hub.onRequest("term.copy", [this](const Request& r) { r.ok({{"text", find(r.params).selectedText()}}); });
    hub.onRequest("term.read", [this](const Request& r) { r.ok({{"text", find(r.params).allText()}}); });

    for (const char* type : {"key", "text", "paste", "mouse", "wheel", "scroll", "select", "resize", "focus"})
        hub.onInput(std::string("term.") + type, [this, type = std::string(type)](Connection& c, const Json& m) {
            const auto it = sessions_.find(TermAddr::parse(text(m, "term"))->id());
            if (it == sessions_.end() || it->second->starting()) return;  // 终端可能刚刚结束
            if (type == "focus" && flag(m, "focused")) current_ = it->second->addr().str();
            it->second->input(c, type, m);
        });
    hub.onClosed([this](Connection& c) {
        for (auto& [id, s] : sessions_) s->detach(c);
    });
    hub.onDrained([this](Connection& c) {
        for (auto& [id, s] : sessions_) s->drained(c);
    });
    for (const char* type : {"term.info", "term.exit", "term.bell", "term.worktree"})
        hub.allowRemoteEvent(type, Hub::Audience::Everyone);
    for (const char* type : {"term.screen", "clipboard.write"})
        hub.allowRemoteEvent(type, Hub::Audience::Viewers);

    files.onGitChanged([this](const std::string& folder, const GitPlace& git) {
        for (auto& [id, s] : sessions_) s->setGit(folder, git);
    });
    ticker_.reset(new uv_timer_t);
    uv_timer_init(loop_, ticker_.get());
    ticker_->data = this;
    uv_timer_start(
        ticker_.get(),
        [](uv_timer_t* t) {
            auto& sessions = static_cast<Terminals*>(t->data)->sessions_;
            for (auto it = sessions.begin(); it != sessions.end();) (it++)->second->tick();
        },
        kTickMs, kTickMs);
}

void Terminals::setColors(const TerminalColors& colors) {
    colors_ = colors;
    for (auto& [id, s] : sessions_) s->setColors(colors);
}

bool Terminals::attended(const std::string& term, std::uint64_t ms) const {
    const auto a = TermAddr::parse(term);
    const auto it = a && a->isLocal() ? sessions_.find(a->id()) : sessions_.end();
    return it != sessions_.end() && it->second->attended(ms);
}

Session& Terminals::find(const Json& p) const {
    const auto a = TermAddr::parse(text(p, "term"));
    const auto it = a ? sessions_.find(a->id()) : sessions_.end();
    if (it == sessions_.end() || it->second->starting())
        throw RequestError("unknown_term", say("没有终端 {}", text(p, "term")));
    return *it->second;
}

// 一个程序是不是真的在这个终端里。环境变量 CERDR_TERM 会被继承，例如从 cerdr 的终端中打开的编辑器，
// 其中的终端也有它，因此还要核对内核给出的终端编号
bool Terminals::owns(const Json& p) const {
    const auto it = p.find("terminal");
    const std::uint64_t given = it != p.end() && it->is_number_unsigned() ? it->get<std::uint64_t>() : 0;
    const Session& s = find(p);
    return given != 0 && !s.ended() && terminalOf(s.pid()) == given;
}

void Terminals::create(const Request& r) {
    const Json& p = r.params;
    const TermAddr addr(std::string(kLocalMachine), "t" + std::to_string(nextId_++));
    Session::Options o;
    PtySpec& program = o.program;
    if (const auto it = p.find("argv"); it != p.end() && it->is_array())
        for (const Json& a : *it)
            if (a.is_string()) program.argv.push_back(a.get<std::string>());
    if (!program.argv.empty()) o.command = program.argv[0];
    o.first = text(p, "first");
    // command 是一行命令，通过用户的 shell 运行，因此能用到其中设置的 PATH。
    // 先清屏，去掉 shell 启动时显示的欢迎信息
    if (const std::string command = text(p, "command"); !command.empty()) {
        o.command = command;
        // 恢复时运行的是另一条命令，以后重新运行仍用原来的
        const std::string line = o.first.empty() ? command : std::exchange(o.first, {});
        program.argv = {userShell(), "-ic", "printf '\\033[H\\033[2J\\033[3J'\n" + line};
    }
    o.intro = text(p, "intro");
    if (const auto it = p.find("resume"); it != p.end() && !it->is_null()) o.resume = resumeFrom(*it);
    o.interrupted = flag(p, "interrupted");
    o.keepOnFailure = !program.argv.empty();
    o.name = text(p, "name");
    program.cwd = expandHome(text(p, "cwd", "~"));
    o.size = sizeFrom(p, {});
    o.colors = colors_;
    program.cols = o.size.cols;
    program.rows = o.size.rows;
    program.env = {{"TERM", "xterm-256color"}, {"COLORTERM", "truecolor"},
                   {"TERM_PROGRAM", "cerdr"},  {"TERM_PROGRAM_VERSION", CERDR_VERSION},
                   {"CERDR_TERM", addr.str()}, {"CERDR_DIR", dir_},
                   {"CERDR_CLI", siblingProgram("cerdr")}, {"PATH", pathWithCli()}};

    if (environment)
        for (const auto& [name, value] : environment()) program.env[name] = value;

    const std::string id = addr.id();
    auto started = [this, r, id](const std::string& error) {
        const auto it = sessions_.find(id);
        if (!error.empty()) {
            // 通常已经退出，立即回收；停在没有响应的目录中的，等它结束后再回收
            const pid_t pid = it->second->pid();
            if (::waitpid(pid, nullptr, WNOHANG) == 0) abandoned_.push_back(pid);
            sessions_.erase(it);
            return r.fail("failed", error);
        }
        Session& s = *it->second;
        // 新建的同时接上，否则很快结束的程序可能来不及显示
        Connection* c = flag(r.params, "attach") ? r.client() : nullptr;
        if (c) s.attach(*c, r.params, false);
        s.publish();
        r.ok(s.describe());
        if (c) s.showNow(*c);
    };
    sessions_[id] = std::make_unique<Session>(loop_, hub_, files_, addr, std::move(o), std::move(started));
}

void Terminals::processesExited() {
    // 只等待自己创建的终端进程；连接其它机器的进程由 libuv 负责
    int status = 0;
    std::erase_if(abandoned_, [](pid_t pid) { return ::waitpid(pid, nullptr, WNOHANG) != 0; });
    std::vector<std::pair<std::string, int>> done;
    for (const auto& [id, s] : sessions_)
        if (!s->ended() && ::waitpid(s->pid(), &status, WNOHANG) == s->pid())
            done.emplace_back(id, codeOf(status));
    for (const auto& [id, code] : done) {
        const auto it = sessions_.find(id);
        if (it == sessions_.end()) continue;
        Session& s = *it->second;
        const std::optional<bool> kept = s.processExited(code);
        if (!kept) continue;  // 启动失败，已经删除
        if (!*kept) {
            remove(id, code);
            continue;
        }
        hub_.broadcast({{"t", "term.exit"}, {"term", s.addr().str()}, {"code", code}, {"kept", true}});
        s.publish();
    }
}

void Terminals::remove(const std::string& id, int code) {
    const auto it = sessions_.find(id);
    const std::string term = it->second->addr().str();
    sessions_.erase(it);
    hub_.broadcast({{"t", "term.exit"}, {"term", term}, {"code", code}, {"kept", false}});
}

void Terminals::stop() {
    for (auto& [id, s] : sessions_) s->signal(SIGHUP);
}

}  // namespace cerdr
