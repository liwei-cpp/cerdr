#include "cli/agent.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <thread>

#include "common/paths.h"
#include "common/say.h"

namespace cerdr {
namespace {

using namespace std::chrono_literals;

constexpr auto kLimit = 20s;  // 最多等这么久，电脑很忙时启动得慢

struct Wanted {
    std::string name, task, branch, folder = std::filesystem::current_path().string();
};

std::optional<Wanted> parse(const std::vector<std::string>& args) {
    Wanted w;
    std::vector<std::string> plain;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const bool worktree = args[i] == "--worktree", folder = args[i] == "--folder";
        if (!worktree && !folder) {
            if (args[i].starts_with("--")) return {};
            plain.push_back(args[i]);
            continue;
        }
        if (++i == args.size() || args[i].empty() || args[i].starts_with("--")) return {};
        if (worktree) w.branch = args[i];
        else w.folder = std::filesystem::absolute(expandHome(args[i])).lexically_normal().string();
    }
    if (plain.size() != 2 || plain[0].empty() || plain[1].empty()) return {};
    w.name = plain[0];
    w.task = plain[1];
    return w;
}

std::string quoted(const std::string& s) {
    std::string out = "'";
    for (const char c : s) out += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return out + "'";
}

Json terminal(const std::string& term, const SendRequest& request) {
    const Json all = request("term.list", {{"machine", "local"}});
    for (const Json& t : all["terms"])
        if (t.value("term", "") == term) return t;
    return nullptr;
}

}  // namespace

int agentCommand(const std::vector<std::string>& args, const SendRequest& request) {
    const auto wanted = parse(args);
    if (!wanted) {
        std::fprintf(stderr, "%s\n", say("用法：cerdr agent <名字> <任务> [--worktree <新分支>] [--folder <目录>]").c_str());
        return 2;
    }
    // 名字也是会话的名字，其它 Claude 用它发消息
    Json p{{"folder", wanted->folder}, {"command", "claude --name " + quoted(wanted->name) + " -- " + quoted(wanted->task)}};
    if (!wanted->branch.empty()) p["worktree"] = {{"branch", wanted->branch}};
    const Json made = request("workspace.create", std::move(p));
    std::string term;
    for (const Json& panel : made["panels"])
        if (term.empty()) term = panel["input"].value("term", "");
    if (const std::string note = made.value("note", ""); !note.empty()) std::printf("%s\n", note.c_str());

    // 开始以后才能给它发消息，因此等它报告自己的会话
    const auto end = std::chrono::steady_clock::now() + kLimit;
    std::string state = say("还没有准备好");
    while (std::chrono::steady_clock::now() < end) {
        const Json t = terminal(term, request);
        if (t.is_null() || t.contains("exit")) {
            const std::string why = t.is_null() ? "" : request("term.read", {{"term", term}}).value("text", "");
            std::fprintf(stderr, "%s\n", (why.empty() ? say("没有启动成功") : say("没有启动成功：{}", why)).c_str());
            return 1;
        }
        if (t["status"].is_object() && t["status"].value("state", "") == "blocked") {
            state = say("正在等用户处理：{}", t["status"].value("message", ""));
            break;
        }
        if (!t["resume"].is_null()) {
            state = say("已经开始");
            break;
        }
        std::this_thread::sleep_for(200ms);
    }
    std::puts(say("{}：{}（{}，{}）", wanted->name, state, term, made.value("folder", "")).c_str());
    return 0;
}

}  // namespace cerdr
