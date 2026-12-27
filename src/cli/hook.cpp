#include "cli/hook.h"

#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>

#include "common/git_place.h"
#include "common/process.h"

namespace fs = std::filesystem;

namespace cerdr {
namespace {

constexpr std::uintmax_t kMaxSize = 1 << 20;  // 更大的文件不显示对比

struct Change {
    std::string file, before, after;
    bool create = false;
};

std::string removeReturns(std::string s) {
    std::erase(s, '\r');
    return s;
}

// Claude Code 准备怎样修改。看不懂时为空
std::optional<Change> changeOf(const Json& hook) {
    const std::string tool = hook.value("tool_name", "");
    const Json& input = hook.at("tool_input");
    Change c;
    c.file = (fs::path(hook.value("cwd", "")) / input.at("file_path").get<std::string>()).lexically_normal().string();
    std::error_code ec;
    const auto kind = fs::status(c.file, ec);
    c.create = !fs::exists(kind);
    if (!c.create) {
        if (!fs::is_regular_file(kind) || fs::file_size(c.file, ec) > kMaxSize || ec) return {};
        std::ifstream in(c.file, std::ios::binary);
        c.before.assign(std::istreambuf_iterator<char>(in), {});
        if (!in.good() && !in.eof()) return {};
    }
    if (tool == "Write") {
        c.after = input.at("content").get<std::string>();
    } else if (tool == "Edit") {
        const std::string from = input.at("old_string"), to = input.at("new_string");
        if (from.empty()) {
            if (!c.before.empty()) return {};
            c.after = to;
        } else {
            // 它看到的内容中换行总是 \n
            if (!c.before.contains(from)) c.before = removeReturns(c.before);
            c.after = c.before;
            auto at = c.after.find(from);
            if (at == std::string::npos) return {};
            for (; at != std::string::npos; at = c.after.find(from, at + to.size())) {
                c.after.replace(at, from.size(), to);
                if (!input.value("replace_all", false)) break;
            }
        }
    } else {
        return {};
    }
    if (c.after.size() > kMaxSize || c.before.contains('\0') || c.after.contains('\0')) return {};
    return c;
}

// 交给 Claude 的意见
std::string asText(const Json& output) {
    std::string list;
    if (const std::string summary = output.value("summary", ""); !summary.empty()) list += "\n- 总体：" + summary;
    for (const Json& c : output.value("comments", Json::array())) {
        list += "\n- " + std::string(c.value("side", "new") == "old" ? "原来的" : "修改后的") + "第 " + std::to_string(c.value("line", 0)) + " 行";
        if (const std::string code = c.value("code", ""); !code.empty()) list += " `" + code + "`";
        list += "：" + c.value("text", "");
    }
    return list;
}

// 按 Claude Code 规定的格式回答
Json answerOf(const Json& output) {
    const auto decide = [](const char* decision, const std::string& reason) {
        return Json{{"hookSpecificOutput", {{"hookEventName", "PreToolUse"}, {"permissionDecision", decision}, {"permissionDecisionReason", reason}}}};
    };
    if (output.value("accept", false)) return decide("allow", "用户在 cerdr 中同意");
    const std::string opinions = asText(output);
    if (!opinions.empty()) return decide("deny", "用户看过这次修改后没有同意，并写了意见，请按意见修改后再次提交：" + opinions);
    // 没有写意见时与在终端里选择“No”相同：停下来，等用户说明
    Json stop = decide("deny", "用户没有同意这次修改");
    stop["continue"] = false;
    stop["stopReason"] = "你没有同意这次修改";
    return stop;
}

}  // namespace

// 会话开始、恢复或者换了编号：告诉 cerdr 重启后怎样继续
static void reportSession(const std::string& term, const Json& hook, const std::function<SendRequest()>& connect) {
    // 在 Claude Code 里运行的 claude -p 等也会报告，它们自己没有控制终端
    const pid_t agent = ::getppid();
    const std::string session = hook.value("session_id", "");
    if (session.empty() || hook.contains("agent_id") || !terminalOf(agent)) return;
    connect()("term.resume", {{"term", term}, {"pid", agent}, {"argv", {"claude", "--resume", session}},
                              {"file", hook.value("transcript_path", "")}, {"fresh", {"claude"}}});
}

// 子 agent 开始工作。它有单独的 git worktree 时，目录这时已经建好，hook 就在其中运行
static void reportWorktree(const std::string& term, const Json& hook, const std::function<SendRequest()>& connect) {
    const GitPlace place = gitPlace(hook.value("cwd", ""));
    const std::uint64_t terminal = terminalAbove(::getppid());
    if (!terminal || place.repo.empty() || place.repo == place.project) return;
    connect()("term.worktree", {{"term", term}, {"terminal", terminal}, {"path", place.repo}, {"project", place.project}});
}

void hookCommand(const std::function<SendRequest()>& connect) {
    const char* term = std::getenv("CERDR_TERM");
    if (!term || !*term) return;
    const Json hook = Json::parse(std::cin);
    if (hook.value("hook_event_name", "") == "SessionStart") return reportSession(term, hook, connect);
    if (hook.value("hook_event_name", "") == "SubagentStart") return reportWorktree(term, hook, connect);
    // hook 自己没有终端，从它往上找到的是 Claude Code 所在的
    const std::uint64_t terminal = terminalAbove(::getppid());
    if (!terminal) return;
    const SendRequest request = connect();
    if (!request("term.owns", {{"term", term}, {"terminal", terminal}}).value("owns", false)) return;
    if (!request("confirm.get", Json::object()).value("on", false)) return;

    // 只代替 Claude Code 询问：其它模式下它自己决定，或者根本不修改
    if (hook.value("hook_event_name", "") != "PreToolUse" || hook.value("permission_mode", "") != "default") return;
    const auto change = changeOf(hook);
    if (!change) return;
    const std::string folder = hook.value("cwd", "");
    Json input{{"file", change->file}, {"before", change->before}, {"after", change->after}, {"create", change->create}, {"agent", "Claude Code"}};
    if (folder.starts_with('/')) input["folder"] = folder;
    const std::string call =
        request("call.start", {{"function", "edit.confirm"}, {"term", term}, {"folder", folder}, {"input", std::move(input)}}).value("call", "");
    // 用户关闭了面板或者 mod 出错时，由 Claude Code 自己询问。用户在终端里按 Esc 时，它会结束这个程序
    const Json result = request("call.wait", {{"call", call}});
    if (result.value("status", "") != "completed") return;
    std::printf("%s\n", answerOf(result["output"]).dump().c_str());
}

}  // namespace cerdr
