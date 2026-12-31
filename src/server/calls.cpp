#include "server/calls.h"

#include <algorithm>
#include <cstdlib>
#include <stdexcept>

#include "common/paths.h"
#include "common/say.h"
#include "server/fields.h"
#include "server/pty.h"
#include "server/uv_handle.h"

namespace cerdr {
namespace {

constexpr std::size_t kKeepResults = 100;        // 结束后仍可以取得结果的调用个数
constexpr std::uint64_t kWindowStartMs = 15000;  // 窗口启动期间不重复打开
constexpr std::uint64_t kWatchMs = 100, kSettledMs = 300;  // agent 停下来这么久以后，收回留着的面板

const auto kIgnore = [](const Json&, const RequestError*) {};

}  // namespace

Calls::Calls(uv_loop_t* loop, Hub& hub, const Catalog& catalog, Workspaces& workspaces, std::string dir)
    : loop_(loop), hub_(hub), catalog_(catalog), workspaces_(workspaces), dir_(std::move(dir)) {
    hub.onLocalRequest("call.start", [this](const Request& r) { start(r); });
    hub.onLocalRequest("call.wait", [this](const Request& r) {
        Call& c = find(r.params);
        if (c.result.is_null())
            c.waiters.push_back(r);
        else
            r.ok(c.result);
    });
    hub.onLocalRequest("call.cancel", [this](const Request& r) {
        Call& c = find(r.params);
        if (c.result.is_null()) finish(c, "cancelled", nullptr);
        r.ok();
    });
    // 以下两个由窗口发出：mod 报告完成，或者无法工作
    hub.onLocalRequest("call.finish", [this](const Request& r) {
        Call& c = ofPanel(r.params);
        Json output;
        try {
            const Json given = r.params.value("output", Json::object());
            if (!given.is_object()) throw std::invalid_argument(say("结果应为一个对象"));
            output = checkedFields(catalog_.data().functions.at(c.function).value("output", Json::object()), given);
        } catch (const std::invalid_argument& e) {
            throw RequestError("bad_output", say("mod 返回的结果不符合定义：{}", e.what()));
        } catch (const std::out_of_range&) {
            throw RequestError("bad_output", say("功能 {} 已经不存在", c.function));
        }
        if (answered) answered(c.workspace);  // 接着可能打开排在后面的，因此先说明
        finish(c, "completed", std::move(output));
        r.ok();
    });
    hub.onLocalRequest("call.fail", [this](const Request& r) {
        finish(ofPanel(r.params), "failed", nullptr, text(r.params, "message", say("mod 出错")));
        r.ok();
    });

    workspaces.onCallDropped([this](const std::string& id) {
        Call* c = byId(id);
        if (!c || !c->result.is_null()) return;
        c->panel.clear();
        if (answered) answered(c->workspace);
        finish(*c, "cancelled", nullptr);
    });
    // 面板换了 mod，排在后面的也跟着换，仍然依次显示
    workspaces.onCallMoved([this](const std::string& id, const std::string& mod) {
        Call* c = byId(id);
        if (!c || !c->result.is_null() || c->mod == mod) return;
        const std::string before = std::exchange(c->mod, mod), workspace = c->workspace;
        for (Call& x : calls_)
            if (x.queued && !x.given && x.workspace == workspace && x.mod == before && x.confirms == c->confirms) x.mod = mod;
        openNext(workspace, before, c->confirms);
    });
    watching_.reset(new uv_timer_t);
    uv_timer_init(loop, watching_.get());
    watching_->data = this;
    hub.onClosed([this](Connection& connection) {
        for (Call& c : calls_)
            if (c.confirms && c.client == connection.serial && c.result.is_null()) finish(c, "cancelled", nullptr);
    });
    hub.onEvent([this](const Json& e) {
        const std::string term = text(e, "term");
        if (text(e, "t") == "term.info") {
            const Json status = e.value("status", Json());
            const std::string state = status.is_object() ? text(status, "state") : "", before = agents_[term].state;
            if (state == before) return;
            agents_[term] = {state, uv_now(loop_)};
            // agent 意外结束时，它运行的命令可能还在
            if (state.empty())
                for (Call& c : calls_)
                    if (c.confirms && c.term == term && c.result.is_null()) finish(c, "cancelled", nullptr, say("发起的程序已经结束"));
            return;
        }
        if (text(e, "t") != "term.exit") return;
        agents_.erase(term);
        if (flag(e, "kept")) return;
        // 发起的终端结束后，没有人再等结果。面板留给用户，其中可能有还没有用到的内容
        for (Call& c : calls_) {
            if (c.term != term || !c.result.is_null()) continue;
            if (!c.confirms) {
                workspaces_.release(c.panel);
                c.panel.clear();
            }
            finish(c, "cancelled", nullptr, say("发起的终端已经结束"));
        }
    });
}

void Calls::start(const Request& r) {
    if (hub_.connected("server"))
        throw RequestError("unsupported", say("其它机器上的终端还不能使用功能"));
    const CatalogData& data = catalog_.data();
    Call c;
    c.function = text(r.params, "function");
    const auto definition = data.functions.find(c.function);
    if (definition == data.functions.end())
        throw RequestError("unknown_function", say("没有功能 {}，用 cerdr functions 查看可以使用的", c.function));
    if (flag(definition->second, "builtin"))
        throw RequestError("unsupported", say("{} 由窗口自己执行，不能这样调用", c.function));
    try {
        const Json given = r.params.value("input", Json::object());
        if (!given.is_object()) throw std::invalid_argument(say("input 应为一个对象"));
        c.input = checkedFields(definition->second["input"], given);
    } catch (const std::invalid_argument& e) {
        throw RequestError("bad_input", e.what());
    }
    c.confirms = flag(definition->second, "confirm");
    c.term = text(r.params, "term");
    std::string with = text(r.params, "with");
    c.given = !with.empty();
    // 前一次确认的面板还在时继续使用它，即使用户刚装了另一个 mod
    if (c.confirms && !c.given)
        for (const auto& [panel, term] : kept_)
            if (term == c.term) with = workspaces_.modOf(panel);
    const Mod& mod = catalog_.choose(c.function, with);
    if (!mod.inWorkspace()) throw RequestError("unsupported", say("{} 属于窗口框架，不能这样调用", c.function));
    if (const std::string why = catalog_.choices().problem(mod.id); !why.empty()) throw RequestError("broken_mod", why);

    c.id = "c" + std::to_string(next_++);
    c.mod = mod.id;
    c.answers = definition->second.contains("output");
    c.client = r.clientSerial();
    c.folder = text(r.params, "folder", "~");
    c.workspace = workspaces_.of(c.term);
    if (c.workspace.empty()) c.workspace = workspaces_.current();

    // 同一个终端再次发起时，新的代替旧的。面板继续使用，其中写了一半的内容还在，因此不能先让给排队的
    bool takesOver = false;
    for (Call& old : calls_) {
        // 确认随发起的连接结束，还没有结束的都有人在等，例如几个子 agent，因此依次显示
        if (c.confirms) break;
        if (!old.result.is_null() || old.function != c.function || old.term != c.term || c.term.empty()) continue;
        const bool same = old.mod == c.mod && old.workspace == c.workspace && !mod.multiple && !old.queued;
        if (same) {
            workspaces_.release(old.panel);
            old.panel.clear();
        }
        takesOver |= same;
        finish(old, "cancelled", nullptr, say("同一个终端发起了新的调用"), !same);
    }
    c.queued = !takesOver && !mod.multiple && std::ranges::any_of(calls_, [&](const Call& x) {
        return x.result.is_null() && x.workspace == c.workspace && x.mod == c.mod && x.confirms == c.confirms;
    });
    calls_.push_back(std::move(c));
    Call& added = calls_.back();
    r.ok({{"call", added.id}});
    if (!added.queued) open(added);
    // 只保留最近的结果
    std::size_t finished = static_cast<std::size_t>(
        std::ranges::count_if(calls_, [](const Call& x) { return !x.result.is_null(); }));
    for (auto it = calls_.begin(); finished > kKeepResults; ++it)
        if (!it->result.is_null()) {
            it = std::prev(calls_.erase(it));
            --finished;
        }
}

void Calls::open(Call& c) {
    c.queued = false;
    Json p{{"function", c.function}, {"mod", c.mod}, {"input", c.input}};
    if (c.answers) {
        p["call"] = c.id;
        p["caller"] = c.term;
    }
    // 还没有任何工作区时，以这个 mod 为主体新建一个
    const bool inWorkspace = !c.workspace.empty();
    if (inWorkspace)
        p["workspace"] = c.workspace;
    else
        p["folder"] = c.folder;
    hub_.call(0, inWorkspace ? "panel.open" : "workspace.create", std::move(p),
              [this, id = c.id, inWorkspace](const Json& ok, const RequestError* e) {
                  Call* c = byId(id);
                  if (!c) return;
                  if (e) {
                      if (c->result.is_null()) finish(*c, "failed", nullptr, e->what());
                      return;
                  }
                  if (!inWorkspace) c->workspace = text(ok, "workspace");
                  // 窗口关着时，与 agent 在终端里询问一样等待
                  if (!c->confirms) showWindow(c->workspace);
                  const std::string panel = text(inWorkspace ? ok : ok["panels"][0], "panel");
                  kept_.erase(panel);
                  if (!c->result.is_null()) return;
                  if (!c->answers) return finish(*c, "completed", Json::object());
                  c->panel = panel;
              });
}

void Calls::finish(Call& c, const std::string& status, Json output, const std::string& message, bool next) {
    c.result = {{"call", c.id}, {"status", status}};
    if (!output.is_null()) c.result["output"] = std::move(output);
    if (!message.empty()) c.result["message"] = message;
    c.input = nullptr;  // 可能是整个文件的内容
    const std::string panel = std::exchange(c.panel, {}), workspace = c.workspace, mod = c.mod;
    const bool keep = c.confirms && status != "failed" && busy(c.term), confirms = c.confirms;
    for (const Request& w : std::exchange(c.waiters, {})) w.ok(c.result);
    if (!panel.empty()) {
        const bool closes = workspaces_.release(panel);
        if (keep) {
            kept_[panel] = c.term;
            uv_timer_start(watching_.get(), [](uv_timer_t* t) { static_cast<Calls*>(t->data)->closeKept(); }, kWatchMs, kWatchMs);
        } else if (closes) {
            hub_.call(0, "panel.close", {{"panel", panel}}, kIgnore);
        }
    }
    if (next) openNext(workspace, mod, confirms);
}

bool Calls::busy(const std::string& term) const {
    const auto it = agents_.find(term);
    return it != agents_.end() && (it->second.state == "working" || it->second.state == "blocked");
}

// agent 停下来以后，不再需要留着的面板
void Calls::closeKept() {
    const std::uint64_t now = uv_now(loop_);
    for (auto it = kept_.begin(); it != kept_.end();) {
        const auto agent = agents_.find(it->second);
        const bool stopped = !busy(it->second) && (agent == agents_.end() || now - agent->second.since >= kSettledMs);
        if (stopped) hub_.call(0, "panel.close", {{"panel", it->first}}, kIgnore);
        it = stopped ? kept_.erase(it) : std::next(it);
    }
    if (kept_.empty()) uv_timer_stop(watching_.get());
}

// 在同一个工作区中等待使用这个 mod 的下一个调用
void Calls::openNext(const std::string& workspace, const std::string& mod, bool confirms) {
    const auto same = [&](const Call& x) {
        return x.result.is_null() && x.workspace == workspace && x.mod == mod && x.confirms == confirms;
    };
    if (std::ranges::any_of(calls_, [&](const Call& x) { return same(x) && !x.queued; })) return;
    const auto next = std::ranges::find_if(calls_, same);
    if (next == calls_.end()) return;
    // 前一个面板关闭后，工作区可能也关闭了
    if (!workspaces_.exists(next->workspace)) next->workspace = workspaces_.of(next->term);
    open(*next);
}

// 窗口关着时打开它，并切换到发起调用的工作区。打不开时调用仍然保留，下次打开窗口时显示
void Calls::showWindow(const std::string& workspace) {
    const std::uint64_t now = uv_now(loop_);
    if (hub_.connected("window") || (windowAsked_ && now - windowAsked_ < kWindowStartMs)) return;
    windowAsked_ = std::max<std::uint64_t>(1, now);
    hub_.call(0, "workspace.select", {{"workspace", workspace}}, kIgnore);
    const char* other = std::getenv("CERDR_WINDOW_PROGRAM");  // 测试时使用
    std::string program = other && *other ? other : siblingProgram("cerdr-window");
    std::vector<std::string> variables = plainEnvironment();
    std::erase_if(variables, [](const std::string& v) { return v.starts_with("CERDR_DIR="); });
    variables.push_back("CERDR_DIR=" + dir_);
    std::vector<char*> env;
    for (auto& v : variables) env.push_back(v.data());
    env.push_back(nullptr);
    char* args[] = {program.data(), nullptr};
    auto* process = new uv_process_t;
    process->data = this;
    uv_process_options_t o{};
    o.file = program.c_str();
    o.args = args;
    o.env = env.data();
    uv_stdio_container_t io[3]{};
    io[0].flags = io[1].flags = UV_IGNORE;
    io[2].flags = UV_INHERIT_FD;
    io[2].data.fd = 2;
    o.stdio = io;
    o.stdio_count = 3;
    o.flags = UV_PROCESS_DETACHED;  // 与 server 互不影响
    o.exit_cb = [](uv_process_t* p, int64_t, int) {
        static_cast<Calls*>(p->data)->windowAsked_ = 0;  // 用户关闭了它，下次可以再打开
        CloseHandle{}(p);
    };
    if (uv_spawn(loop_, process, &o) != 0) CloseHandle{}(process);
}

Calls::Call* Calls::byId(const std::string& id) {
    const auto it = std::ranges::find(calls_, id, &Call::id);
    return it != calls_.end() ? &*it : nullptr;
}

Calls::Call& Calls::find(const Json& p) {
    if (Call* c = byId(text(p, "call"))) return *c;
    throw RequestError("unknown_call", say("没有调用 {}", text(p, "call")));
}

Calls::Call& Calls::ofPanel(const Json& p) {
    const std::string panel = text(p, "panel");
    const auto it = std::ranges::find(calls_, panel, &Call::panel);
    if (panel.empty() || it == calls_.end()) throw RequestError("no_call", say("没有人在等这个面板的结果"));
    return *it;
}

}  // namespace cerdr
