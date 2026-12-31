#include "cli/hook.h"

#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <thread>

#include "common/git_place.h"
#include "common/process.h"
#include "common/say.h"

namespace fs = std::filesystem;

namespace cerdr {
namespace {

constexpr std::uintmax_t kMaxSize = 1 << 20;  // 更大的文件不显示对比
constexpr std::streamoff kTail = 1 << 20;      // 在对话记录的最后这么多字节里找用量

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
    if (const std::string summary = output.value("summary", ""); !summary.empty()) list += "\n" + say("- 总体：{}", summary);
    for (const Json& c : output.value("comments", Json::array())) {
        const std::string line = c.value("code", ""), code = line.empty() ? "" : " `" + line + "`", opinion = c.value("text", "");
        const int at = c.value("line", 0);
        list += "\n" + (c.value("side", "new") == "old" ? say("- 原来的第 {} 行{}：{}", at, code, opinion) : say("- 修改后的第 {} 行{}：{}", at, code, opinion));
    }
    return list;
}

// 按 Claude Code 规定的格式回答
Json answerOf(const Json& output) {
    const auto decide = [](const char* decision, const std::string& reason) {
        return Json{{"hookSpecificOutput", {{"hookEventName", "PreToolUse"}, {"permissionDecision", decision}, {"permissionDecisionReason", reason}}}};
    };
    if (output.value("accept", false)) return decide("allow", say("用户在 cerdr 中同意"));
    const std::string opinions = asText(output);
    if (!opinions.empty()) return decide("deny", say("用户看过这次修改后没有同意，并写了意见，请按意见修改后再次提交：{}", opinions));
    // 没有写意见时与在终端里选择“No”相同：停下来，等用户说明
    Json stop = decide("deny", say("用户没有同意这次修改"));
    stop["continue"] = false;
    stop["stopReason"] = say("你没有同意这次修改");
    return stop;
}

struct Answer {
    std::string model;
    std::int64_t used = 0;
};

// 对话记录中的最后一次应答：使用的模型，这时上下文里有多少。算法与 Claude Code 自己的 total_input_tokens 相同。
// 没有找到时为空
std::optional<Answer> lastAnswer(const std::string& transcript) {
    std::ifstream in(transcript, std::ios::binary | std::ios::ate);
    if (!in) return {};
    in.seekg(std::max<std::streamoff>(0, static_cast<std::streamoff>(in.tellg()) - kTail));
    const std::string tail{std::istreambuf_iterator<char>(in), {}};
    for (std::size_t end = tail.size(); end > 0;) {
        const std::size_t before = tail.rfind('\n', end - 1), from = before == std::string::npos ? 0 : before + 1;
        const std::string line = tail.substr(from, end - from);
        end = before == std::string::npos ? 0 : before;
        if (!line.contains("\"usage\"")) continue;
        const Json m = Json::parse(line, nullptr, false);
        // 子 agent 的上下文是另外的；接口出错时的说明不是模型写的
        if (!m.is_object() || m.value("type", "") != "assistant" || m.value("isSidechain", false)) continue;
        const Json message = m.value("message", Json::object());
        if (message.value("model", "") == "<synthetic>" || !message.contains("usage")) continue;
        Answer a{message.value("model", ""), 0};
        for (const char* k : {"input_tokens", "cache_creation_input_tokens", "cache_read_input_tokens"}) a.used += message["usage"].value(k, std::int64_t(0));
        return a;
    }
    return {};
}

}  // namespace

// 使用的模型、思考强度，以及上下文用了多少。会话开始时没有给出思考强度，环境变量 CLAUDE_EFFORT 可能是从外面继承的，不能用。新的会话和刚压缩过的只知道模型，继续以前的会话时从记录中得知。
// 不说还剩多少：到哪里会自动压缩由用户的设置和模型决定，hook 不知道，按模型的上限算会差一倍以上
static void reportContext(const std::string& term, const Json& hook, const SendRequest& request) {
    Json p{{"term", term}, {"pid", ::getppid()}, {"model", hook.value("model", "")}};
    if (const auto it = hook.find("effort"); it != hook.end() && it->is_object()) p["effort"] = it->value("level", "");
    const std::string event = hook.value("hook_event_name", "");
    if (event != "SessionStart" || hook.value("source", "") == "resume") {
        if (event == "Stop") std::this_thread::sleep_for(std::chrono::milliseconds(500));  // 最后的应答写得比 hook 晚
        const auto last = lastAnswer(hook.value("transcript_path", ""));
        if (!last && event != "SessionStart") return;
        if (last) p["used"] = last->used;
        if (last && p["model"] == "") p["model"] = last->model;  // 继续以前的会话时没有给出
    }
    request("term.agent", std::move(p));
}

// 会话开始、恢复或者换了编号：告诉 cerdr 重启后怎样继续
static void reportSession(const std::string& term, const Json& hook, const std::function<SendRequest()>& connect) {
    // 在 Claude Code 里运行的 claude -p 等也会报告，它们自己没有控制终端
    const pid_t agent = ::getppid();
    const std::string session = hook.value("session_id", "");
    if (session.empty() || hook.contains("agent_id") || !terminalOf(agent)) return;
    const SendRequest request = connect();
    request("term.resume", {{"term", term}, {"pid", agent}, {"argv", {"claude", "--resume", session}},
                            {"file", hook.value("transcript_path", "")}, {"fresh", {"claude"}}});
    reportContext(term, hook, request);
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
    const std::string event = hook.value("hook_event_name", "");
    if (event == "SessionStart") return reportSession(term, hook, connect);
    if (event == "SubagentStart") return reportWorktree(term, hook, connect);
    if (event == "Stop" || event == "PostToolBatch") {
        ::alarm(10);  // Claude Code 不等它，也就没有时限；后台程序没有响应时自己结束
        if (!hook.contains("agent_id") && terminalOf(::getppid())) reportContext(term, hook, connect());
        return;
    }
    // hook 自己没有终端，从它往上找到的是 Claude Code 所在的
    const std::uint64_t terminal = terminalAbove(::getppid());
    if (!terminal) return;
    const SendRequest request = connect();
    if (!request("term.owns", {{"term", term}, {"terminal", terminal}}).value("owns", false)) return;
    if (!request("confirm.get", Json::object()).value("on", false)) return;

    // 只代替 Claude Code 询问：其它模式下它自己决定，或者根本不修改
    if (event != "PreToolUse" || hook.value("permission_mode", "") != "default") return;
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
