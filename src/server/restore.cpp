#include "server/restore.h"

#include <unistd.h>

#include <cstdio>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <utility>

#include "common/say.h"
#include "server/background.h"
#include "server/resume.h"
#include "server/text_file.h"

namespace fs = std::filesystem;

namespace cerdr {
namespace {

constexpr int kVersion = 1;
constexpr int kTries = 3;                    // 恢复后连续几次意外退出，就不再恢复
constexpr std::uint64_t kSaveMs = 3000;      // 两次查看的间隔
constexpr std::uint64_t kCheckMs = 1500;     // 检查目录和文件最多等待的时间

// 需要检查的目录和文件，存在时值为真
using Places = std::map<std::string, bool>;

template <class F>
void eachTerminal(Json& state, F use) {
    for (Json& w : state["workspaces"]) {
        if (!w.is_object() || !w.contains("panels") || !w["panels"].is_array()) continue;
        for (Json& p : w["panels"])
            if (p.is_object() && p.contains("terminal") && p["terminal"].is_object()) use(p["terminal"]);
    }
}

// 保存的终端应当怎样启动，即 term.create 的参数
Json startOf(const Json& t, const Places& found, std::set<std::string>& resumed) {
    const std::string folder = text(t, "cwd");
    Json p{{"name", text(t, "name")}, {"cols", num(t, "cols", 80)}, {"rows", num(t, "rows", 24)}, {"cwd", folder}};
    Json how;
    try {
        if (t.contains("resume") && t["resume"].is_object()) how = resumeFrom(t["resume"]);
    } catch (const std::runtime_error&) {  // 文件被改动过，当作没有
    }
    const auto exists = [&](const std::string& path) {
        const auto it = found.find(path);
        return it != found.end() && it->second;
    };
    if (!exists(folder)) {
        // 不能在别的目录里继续，agent 会改错文件
        p["cwd"] = "~";
        std::string intro = say("原来的目录打不开：{}", folder) + "\r\n";
        if (!how.is_null()) intro += say("没有恢复其中的会话。目录恢复以后，在其中运行：{}", commandLine(how["argv"])) + "\r\n";
        p["intro"] = intro + "\r\n";
        return p;
    }
    if (how.is_null()) return p;
    // 从菜单等处用命令启动的，仍然没有 shell。其它命令不重新运行，因此只在能恢复时使用
    p["command"] = text(t, "command");
    // 同一个会话不能在两处使用
    if (!resumed.insert(commandLine(how["argv"])).second) {
        p.erase("command");
        return p;
    }
    if (const std::string file = text(how, "file"); !file.empty() && !exists(file)) {
        if (how["fresh"].is_null()) p.erase("command");
        else p["first"] = commandLine(how["fresh"]);
        return p;
    }
    p["first"] = commandLine(how["argv"]);
    p["resume"] = how;
    p["interrupted"] = flag(t, "interrupted");
    return p;
}

}  // namespace

Restore::Restore(uv_loop_t* loop, Workspaces& workspaces, std::string stateFile)
    : loop_(loop), workspaces_(workspaces), file_(std::move(stateFile)) {}

std::optional<Json> Restore::read() {
    const auto content = readText(file_);
    if (!content) return {};
    Json state = Json::parse(*content, nullptr, false);
    if (state.is_object() && num(state, "version", 0) == kVersion && state.contains("workspaces") &&
        state["workspaces"].is_array() && num(state, "tries", 0) < kTries)
        return state;
    std::error_code ec;
    fs::rename(file_, file_ + ".bad", ec);
    std::fprintf(stderr, "%s\n", say("没有恢复工作区，原来的内容在 {}.bad", file_).c_str());
    return {};
}

void Restore::start(std::function<void()> done) {
    auto state = read();
    if (!state) {
        begin();
        return done();
    }
    saved_ = *state;
    Json marked = *state;
    marked["tries"] = num(marked, "tries", 0) + 1;
    writeText(file_, marked.dump() + "\n");

    // 每个地方单独检查：有一个没有响应时，不影响其它的
    struct Check {
        Json state;
        Places found;
        std::size_t left = 0;
        Handle<uv_timer_t> limit;
        std::function<void()> then;
        void finish() {
            limit.reset();
            if (const auto next = std::exchange(then, nullptr)) next();
        }
    };
    auto check = std::make_shared<Check>();
    check->state = std::move(*state);
    eachTerminal(check->state, [&](const Json& t) {
        check->found[text(t, "cwd")] = false;
        if (t.contains("resume") && t["resume"].is_object())
            if (const std::string file = text(t["resume"], "file"); !file.empty()) check->found[file] = false;
    });
    check->then = [this, c = check.get(), done = std::move(done)] {
        std::set<std::string> resumed;
        eachTerminal(c->state, [&](Json& t) { t = startOf(t, c->found, resumed); });
        workspaces_.restore(c->state, [this, done] {
            begin();
            done();
        });
    };
    check->left = check->found.size();
    if (!check->left) return check->finish();
    check->limit.reset(new uv_timer_t);
    uv_timer_init(loop_, check->limit.get());
    check->limit->data = check.get();  // 下面的每一项都保留着 check
    uv_timer_start(check->limit.get(), [](uv_timer_t* t) { static_cast<Check*>(t->data)->finish(); }, kCheckMs, 0);
    for (const auto& [path, _] : check->found) {
        auto exists = std::make_shared<bool>(false);
        inBackground(
            loop_,
            [exists, path] {
                std::error_code ec;
                *exists = fs::exists(path, ec) && ::access(path.c_str(), fs::is_directory(path, ec) ? X_OK : R_OK) == 0;
            },
            [check, exists, path] {
                if (!check->then) return;  // 已经不再等待
                check->found[path] = *exists;
                if (--check->left == 0) check->finish();
            });
    }
}

void Restore::begin() {
    timer_.reset(new uv_timer_t);
    uv_timer_init(loop_, timer_.get());
    timer_->data = this;
    uv_timer_start(timer_.get(), [](uv_timer_t* t) { static_cast<Restore*>(t->data)->tick(); }, kSaveMs, kSaveMs);
}

// 写入的是上一次看到的样子：在那以后仍然正常运行，说明不是正在关机
void Restore::tick() {
    if (stopping_) return;
    if (seen_ && seen_ != written_) write(*seen_);
    seen_ = workspaces_.save();
}

void Restore::write(const Json& state) {
    Json all = state;
    all["version"] = kVersion;
    if (const std::string error = writeText(file_, all.dump(-1, ' ', false, Json::error_handler_t::replace) + "\n"); !error.empty()) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return;  // 下次再试
    }
    written_ = state;
    saved_ = nullptr;
}

void Restore::stopping() {
    if (!timer_) return;  // 还没有恢复完，文件中仍是原来的
    write(workspaces_.save());
    stopping_ = true;
}

void Restore::interrupted() {
    if (stopping_ || saved_.is_null()) return;
    // 刚恢复就停止，不算意外退出
    writeText(file_, saved_.dump() + "\n");
}

}  // namespace cerdr
