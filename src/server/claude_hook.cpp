#include "server/claude_hook.h"

#include <algorithm>
#include <filesystem>
#include <memory>
#include <stdexcept>

#include "server/text_file.h"

namespace fs = std::filesystem;

namespace cerdr {
namespace {

using Ordered = nlohmann::ordered_json;  // 保持用户文件中的顺序

constexpr const char* kFunction = "edit.confirm";
constexpr const char* kEvent = "PermissionRequest";
// CERDR_CLI 只在 cerdr 的终端里有值，指向正在运行的那一份 cerdr。因此这里不用写它的位置，
// 移动或删除它以后，这条命令同样什么都不做
constexpr const char* kMark = "\"$CERDR_CLI\" hook";
constexpr const char* kCommand = "[ -x \"$CERDR_CLI\" ] && exec \"$CERDR_CLI\" hook; exit 0";
constexpr int kTimeout = 7 * 24 * 3600;  // 秒。用户可能很久以后才回答；超时后终端里的询问仍然有效

bool isOurs(const Ordered& hook) {
    return hook.is_object() && hook.contains("command") && hook["command"].is_string() &&
           hook["command"].get<std::string>().find(kMark) != std::string::npos;
}

// 在设置中加入或去掉这条 hook，其余内容和顺序不变
std::string changed(const std::string& text, bool on) {
    Ordered all = Ordered::object();
    if (text.find_first_not_of(" \t\r\n") != std::string::npos) all = Ordered::parse(text);
    if (!all.is_object()) throw std::runtime_error("内容应为一个对象");
    if (const auto hooks = all.find("hooks"); hooks != all.end()) {
        if (!hooks->is_object()) throw std::runtime_error("hooks 应为一个对象");
        if (const auto groups = hooks->find(kEvent); groups != hooks->end()) {
            if (!groups->is_array()) throw std::runtime_error(std::string(kEvent) + " 应为数组");
            for (std::size_t i = groups->size(); i-- > 0;) {
                Ordered& group = (*groups)[i];
                if (!group.is_object() || !group.contains("hooks") || !group["hooks"].is_array()) continue;
                Ordered& list = group["hooks"];
                const std::size_t before = list.size();
                for (std::size_t k = list.size(); k-- > 0;)
                    if (isOurs(list[k])) list.erase(k);
                if (list.empty() && before > 0) groups->erase(i);
            }
            if (groups->empty()) hooks->erase(kEvent);
        }
        if (hooks->empty()) all.erase("hooks");
    }
    if (on)
        all["hooks"][kEvent].push_back(
            {{"matcher", "Edit|Write"}, {"hooks", Ordered::array({{{"type", "command"}, {"command", kCommand}, {"timeout", kTimeout}}})}});
    // 与 Claude Code 自己写入时的格式相同，缩进跟随原来的文件
    int indent = 2;
    if (const auto line = text.find("\n "); line != std::string::npos)
        indent = static_cast<int>(text.find_first_not_of(' ', line + 1) - line - 1);
    return all.dump(indent) + (text.empty() || text.ends_with('\n') ? "\n" : "");
}

bool registered(const std::string& text) {
    const Ordered all = Ordered::parse(text, nullptr, false);
    if (!all.is_object() || !all.contains("hooks") || !all["hooks"].is_object()) return false;
    const Ordered groups = all["hooks"].value(kEvent, Ordered::array());
    for (const Ordered& group : groups)
        if (group.is_object())
            for (const Ordered& hook : group.value("hooks", Ordered::array()))
                if (isOurs(hook)) return true;
    return false;
}

}  // namespace

ClaudeHook::ClaudeHook(uv_loop_t* loop, Hub& hub, Catalog& catalog, std::string agentDir, std::string stateFile)
    : loop_(loop), hub_(hub), catalog_(catalog), agentDir_(std::move(agentDir)), file_(agentDir_ + "/settings.json"),
      stateFile_(std::move(stateFile)) {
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
    hub.onLocalRequest("confirm.set", [this](const Request& r) { set(r); });
    catalog.onChanged([this] { announce(); });  // 能提供这个功能的 mod 可能有变化
    turns_.add([this](Turns::Done done) { check(done); });
}

Json ClaudeHook::describe() const {
    const bool possible = !catalog_.safe() && !catalog_.choices().providers(kFunction).empty();
    return {{"agent", "Claude Code"}, {"available", installed_}, {"file", file_}, {"on", on_},
            {"ask", installed_ && !on_ && answer_.empty() && possible}};
}

void ClaudeHook::check(std::function<void()> done) {
    struct Found {
        bool installed = false, on = false;
    };
    auto found = std::make_shared<Found>();
    inBackground(
        loop_,
        [found, dir = agentDir_, file = file_] {
            std::error_code ec;
            found->installed = fs::is_directory(dir, ec);
            if (const auto text = readText(file)) found->on = registered(*text);
        },
        [this, found, done] {
            installed_ = found->installed;
            on_ = found->on;
            // 用户自己在设置中去掉了它，不再询问，也不再写回去
            if (installed_ && !on_ && answer_ == "on") remember("off");
            announce();
            done();
        });
}

void ClaudeHook::set(const Request& r) {
    if (!r.params.contains("on") || !r.params["on"].is_boolean()) throw RequestError("bad_request", "缺少 on");
    turns_.add([this, r, on = flag(r.params, "on")](Turns::Done done) {
        auto error = std::make_shared<std::string>();
        inBackground(
            loop_,
            [error, on, dir = agentDir_, file = file_] {
                std::error_code ec;
                if (!fs::is_directory(dir, ec)) {
                    *error = "没有找到 Claude Code 的设置目录 " + dir;
                    return;
                }
                const auto text = readText(file);
                if (!text && fs::exists(file, ec)) {
                    *error = "无法读取 " + file;
                    return;
                }
                if (registered(text.value_or("")) == on) return;
                try {
                    *error = writeText(file, changed(text.value_or(""), on));
                } catch (const Ordered::parse_error& e) {
                    const auto line = 1 + std::ranges::count(text->substr(0, e.byte), '\n');
                    *error = "没有修改 " + file + "，第 " + std::to_string(line) + " 行附近有语法错误";
                } catch (const std::exception& e) {
                    *error = "没有修改 " + file + "：" + e.what();
                }
            },
            [this, r, on, error, done] {
                if (error->empty()) remember(on ? "on" : "off");
                check([this, r, error, done] {
                    if (error->empty()) r.ok(describe());
                    else r.fail("failed", *error);
                    done();
                });
            });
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
