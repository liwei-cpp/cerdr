#include "server/sounds.h"

#include <signal.h>

#include <algorithm>
#include <array>
#include <utility>
#include <vector>

#include "server/pty.h"

namespace cerdr {
namespace {

constexpr std::uint64_t kTogetherMs = 250;       // 这段时间里的几件事只响一次
constexpr std::uint64_t kLimitMs = 15 * 1000;    // 一个声音最长播放多久
constexpr std::uint64_t kQuickMs = 1000;         // 这么快就失败，说明这个程序不能用
constexpr std::uint64_t kPresentMs = 30 * 1000;  // 用户这段时间里操作过，说明就在跟前

// 能播放声音的程序，依次尝试。不用 aplay：遇到不认识的格式时，它会当成声音数据播放，发出噪声
const std::vector<std::vector<std::string>> kPlayers = {
#ifdef __APPLE__
    {"afplay"},
#endif
    {"pw-play"},
    {"paplay"},
    {"ffplay", "-nodisp", "-autoexit", "-loglevel", "quiet"},
    {"mpg123", "-q"},
    {"mpv", "--no-video", "--really-quiet"},
};

// 同时有几件事时，靠后的更要紧
int rank(const std::string& state) {
    constexpr std::array kOrder = {"", "done", "notice", "error", "blocked"};
    return static_cast<int>(std::ranges::find(kOrder, state) - kOrder.begin());
}

}  // namespace

Sounds::Sounds(uv_loop_t* loop, Hub& hub, Catalog& catalog, const Terminals& terminals)
    : loop_(loop), hub_(hub), catalog_(catalog), terminals_(terminals) {
    for (auto* t : {&delay_, &limit_}) {
        t->reset(new uv_timer_t);
        uv_timer_init(loop, t->get());
        (*t)->data = this;
    }
    hub.onEvent([this](const Json& e) {
        const std::string type = text(e, "t");
        if (type == "term.info") terminalChanged(e);
        else if (type == "term.exit") states_.erase(text(e, "term"));
        else if (type == "workspace.info") workspaceChanged(e);
        else if (type == "workspace.closed") workspaces_.erase(text(e, "workspace"));
    });
}

Sounds::~Sounds() {
    if (process_) uv_process_kill(process_.get(), SIGTERM);
}

void Sounds::terminalChanged(const Json& e) {
    const Json status = e.value("status", Json()), notice = e.value("notice", Json());
    const std::string now = status.is_object() ? text(status, "state") : notice.is_object() ? "notice" : "";
    const std::string term = text(e, "term"), before = std::exchange(states_[term], now);
    if (now == before || terminals_.attended(term, kPresentMs)) return;
    // 用户正看着这个终端时，做完以后直接变成空闲，不经过 done
    if (now == "blocked" || now == "error" || now == "notice") want(now);
    else if (now == "done" ? before == "working" || before == "blocked"
                          : now == "idle" && before == "working" && TermAddr::parse(term)->isLocal())
        want("done");
}

// 有面板请用户做事，例如审阅。终端仍在工作，因此从状态看不出来
void Sounds::workspaceChanged(const Json& e) {
    Workspace& w = workspaces_[text(e, "workspace")];
    std::map<std::string, std::string> calls;
    bool present = w.answeredAt && uv_now(loop_) - w.answeredAt < kPresentMs, asked = false;
    for (const Json& p : e.value("panels", Json::array())) {
        const std::string call = text(p, "call"), panel = text(p, "panel");
        if (const Json input = p.value("input", Json()); input.is_object())
            present = present || terminals_.attended(text(input, "term"), kPresentMs);
        if (call.empty()) continue;
        const auto old = w.calls.find(panel);
        asked = asked || old == w.calls.end() || old->second != call;
        calls[panel] = call;
    }
    w.calls = std::move(calls);
    if (asked && !present) want("blocked");
}

void Sounds::want(const std::string& state) {
    // 声音应当在用户那台电脑上响，而这里只是替它运行终端
    if (hub_.connected("server") || !catalog_.data().sounds.contains(state)) return;
    if (rank(state) > rank(wanted_)) wanted_ = state;
    if (!uv_is_active(reinterpret_cast<uv_handle_t*>(delay_.get())) && file_.empty())
        uv_timer_start(delay_.get(), [](uv_timer_t* t) { static_cast<Sounds*>(t->data)->play(); }, kTogetherMs, 0);
}

void Sounds::play() {
    const auto& sounds = catalog_.data().sounds;
    const auto it = sounds.find(std::exchange(wanted_, {}));
    if (it == sounds.end()) return;
    file_ = it->second;
    start();
}

void Sounds::start() {
    for (; player_ < kPlayers.size(); ++player_) {
        std::vector<std::string> argv = kPlayers[player_], variables = plainEnvironment();
        argv.push_back(file_);
        std::vector<char*> args, env;
        for (auto& a : argv) args.push_back(a.data());
        for (auto& v : variables) env.push_back(v.data());
        args.push_back(nullptr);
        env.push_back(nullptr);
        uv_process_options_t o{};
        uv_stdio_container_t io[3]{};
        o.file = args[0];
        o.args = args.data();
        o.env = env.data();
        o.stdio = io;
        o.stdio_count = 3;
        o.exit_cb = [](uv_process_t* p, int64_t code, int signal) { static_cast<Sounds*>(p->data)->stopped(code == 0 && signal == 0); };
        process_.reset(new uv_process_t);
        process_->data = this;
        startedAt_ = uv_now(loop_);
        if (uv_spawn(loop_, process_.get(), &o) != 0) continue;  // 没有安装，试下一个
        uv_timer_start(limit_.get(), [](uv_timer_t* t) {
            if (auto* self = static_cast<Sounds*>(t->data); self->process_) uv_process_kill(self->process_.get(), SIGTERM);
        }, kLimitMs, 0);
        return;
    }
    player_ = 0;
    process_.reset();
    catalog_.warn("sounds", "不能播放声音 " + std::exchange(file_, {}) +
                                "：文件不能用，或者没有安装 pw-play、paplay、ffplay、mpg123、mpv 中的任何一个。"
                                "不需要声音时，在 settings.json 中写 \"sounds\": false");
}

void Sounds::stopped(bool ok) {
    process_.reset();
    uv_timer_stop(limit_.get());
    // 有的程序装了也不能用，例如没有运行 PipeWire，或者不认识这种格式
    if (!ok && uv_now(loop_) - startedAt_ < kQuickMs) {
        ++player_;
        return start();
    }
    if (ok) catalog_.warn("sounds", "");
    player_ = 0;
    file_.clear();
    if (!wanted_.empty()) want(std::exchange(wanted_, {}));
}

}  // namespace cerdr
