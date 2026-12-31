#include "server/claude_hook.h"

#include <cstdlib>
#include <filesystem>
#include <memory>
#include <sstream>

#include "common/language.h"
#include "common/paths.h"
#include "common/say.h"
#include "server/text_file.h"

namespace fs = std::filesystem;

namespace cerdr {
namespace {

using Ordered = nlohmann::ordered_json;  // 保持用户文件中的顺序

constexpr const char* kFunction = "edit.confirm";
constexpr const char* kPlugins = "CLAUDE_CODE_PLUGIN_DIRS";  // Claude Code 2.1.280 起支持，更早的版本会忽略

// 在 bundledDir 中
constexpr const char* kConfirm = "claude-code";          // 修改文件之前确认
constexpr const char* kSession = "claude-code-session";  // 报告会话编号，重启后用来恢复

// cerdr 自己的插件，也可能是另一个 cerdr 的，或者另一种语言的
bool isOurs(const fs::path& dir) {
    if (dir.filename() != kConfirm && dir.filename() != kSession) return false;
    const fs::path in = dir.parent_path();
    return in.string().ends_with("/share/cerdr") || in.parent_path().string().ends_with("/share/cerdr");
}

// 最初的版本把 hook 写在用户的设置里，现在不需要了。返回去掉它以后的内容，没有时为空，其余内容和顺序不变
std::string withoutOld(const std::string& text) {
    Ordered all = Ordered::parse(text, nullptr, false);
    if (!all.is_object() || !all.contains("hooks") || !all["hooks"].is_object()) return {};
    Ordered& hooks = all["hooks"];
    const auto groups = hooks.find("PermissionRequest");
    if (groups == hooks.end() || !groups->is_array()) return {};
    bool found = false;
    for (std::size_t i = groups->size(); i-- > 0;) {
        Ordered& group = (*groups)[i];
        if (!group.is_object() || !group.contains("hooks") || !group["hooks"].is_array()) continue;
        Ordered& list = group["hooks"];
        const bool had = !list.empty();
        for (std::size_t k = list.size(); k-- > 0;) {
            if (!list[k].is_object() || !list[k].contains("command") || !list[k]["command"].is_string()) continue;
            if (!list[k]["command"].get<std::string>().contains("\"$CERDR_CLI\" hook")) continue;
            list.erase(k);
            found = true;
        }
        if (had && list.empty()) groups->erase(i);
    }
    if (!found) return {};
    if (groups->empty()) hooks.erase("PermissionRequest");
    if (hooks.empty()) all.erase("hooks");
    int indent = 2;
    if (const auto line = text.find("\n "); line != std::string::npos)
        indent = static_cast<int>(text.find_first_not_of(' ', line + 1) - line - 1);
    return all.dump(indent) + (text.ends_with('\n') ? "\n" : "");
}

}  // namespace

ClaudeHook::ClaudeHook(uv_loop_t* loop, Hub& hub, Catalog& catalog, std::string agentDir, std::string stateFile)
    : loop_(loop), hub_(hub), catalog_(catalog), agentDir_(std::move(agentDir)), stateFile_(std::move(stateFile)) {
    if (const auto saved = readText(stateFile_)) {
        const Json state = Json::parse(*saved, nullptr, false);
        if (state.is_object()) answer_ = text(state, "answer");
    }
    hub.onLocalRequest("confirm.get", [this](const Request& r) {
        turns_.add([this, r](Turns::Done done) {
            check([this, r, done] {
                r.ok(describe());
                done();
            });
        });
    });
    hub.onLocalRequest("confirm.set", [this](const Request& r) {
        if (!r.params.contains("on") || !r.params["on"].is_boolean()) throw RequestError("bad_request", say("缺少 on"));
        remember(flag(r.params, "on") ? "on" : "off");
        announce();
        r.ok(describe());
    });
    catalog.onChanged([this] { announce(); });  // 能提供这个功能的 mod 可能有变化
    turns_.add([this](Turns::Done done) {
        auto found = std::make_shared<bool>(false);
        inBackground(
            loop_,
            [found, file = agentDir_ + "/settings.json"] {
                const auto text = readText(file);
                const std::string now = text ? withoutOld(*text) : "";
                *found = !now.empty() && writeText(file, now).empty();
            },
            [this, found, done] {
                if (*found && answer_.empty()) remember("on");
                check(done);
            });
    });
}

std::vector<std::pair<std::string, std::string>> ClaudeHook::environment() const {
    // 保留用户自己设置的。后台程序可能是从 cerdr 的终端里启动的，那里已经有这一项
    const char* own = std::getenv(kPlugins);
    std::istringstream all(own ? own : "");
    std::string dirs;
    for (std::string dir; std::getline(all, dir, ':');)
        if (!dir.empty() && !isOurs(dir)) dirs += dir + ':';
    const auto plugin = [](const char* name) { return inLanguage(bundledDir(), name, currentLanguage()); };
    dirs += plugin(kSession);
    // 还没有回答时也加上，这样用户同意以后，已经打开的终端里同样有效
    if (answer_ != "off") dirs += ":" + plugin(kConfirm);
    return {{kPlugins, dirs}};
}

Json ClaudeHook::describe() const {
    const bool possible = !catalog_.safe() && !catalog_.choices().providers(kFunction).empty();
    return {{"agent", "Claude Code"}, {"available", installed_}, {"on", answer_ == "on"},
            {"ask", installed_ && answer_.empty() && possible}};
}

void ClaudeHook::check(std::function<void()> done) {
    auto installed = std::make_shared<bool>(false);
    inBackground(
        loop_,
        [installed, dir = agentDir_] {
            std::error_code ec;
            *installed = fs::is_directory(dir, ec);
        },
        [this, installed, done] {
            installed_ = *installed;
            announce();
            done();
        });
}

void ClaudeHook::remember(const std::string& answer) {
    answer_ = answer;
    writeText(stateFile_, Json{{"answer", answer_}}.dump(2) + "\n");
}

void ClaudeHook::announce() {
    Json now = describe();
    if (now == announced_) return;
    announced_ = now;
    now["t"] = "confirm.changed";
    hub_.broadcast(now);
}

}  // namespace cerdr
