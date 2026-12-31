#include "cli/functions.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <stdexcept>

#include "common/paths.h"
#include "common/say.h"

namespace cerdr {
namespace {

struct UsageError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

bool forAgents(const Json& f) { return f.value("agent", false) && !f.value("builtin", false); }

void printFields(const std::string& title, const Json& fields, const std::string& indent = "    ") {
    if (!title.empty()) std::printf("  %s\n", title.c_str());
    for (const auto& [name, f] : fields.items()) {
        std::string note = f.value("type", "");
        if (f.value("required", false)) note += say("，必需");
        if (f.contains("default")) note += say("，默认 {}", f["default"].is_string() ? f["default"].get<std::string>() : f["default"].dump());
        std::printf("%s%s\n", indent.c_str(), say("{}（{}）{}", name, note, f.value("description", "")).c_str());
        if (f.contains("fields")) printFields("", f["fields"], indent + "  ");
    }
}

int list(const std::vector<std::string>& args, const Json& functions) {
    const bool json = !args.empty() && args.back() == "--json";
    const std::string only = args.size() > (json ? 1u : 0u) ? args[0] : "";
    Json shown = Json::array();
    for (const Json& f : functions)
        if (only.empty() ? forAgents(f) : f.value("id", "") == only) shown.push_back(f);
    if (!only.empty() && shown.empty()) throw std::runtime_error(say("没有功能 {}", only));
    if (json) {
        std::printf("%s\n", shown.dump(2).c_str());
        return 0;
    }
    for (const Json& f : shown) {
        const std::string id = f.value("id", "");
        std::printf("%s  %s%s\n  %s\n", id.c_str(), f.value("title", "").c_str(),
                    f["providers"].empty() ? say("（不可用：没有安装能提供它的 mod）").c_str() : "", f.value("description", "").c_str());
        if (!f["input"].empty()) printFields(say("输入"), f["input"]);
        if (f.contains("output")) printFields(say("结果"), f["output"]);
        std::printf("\n");
    }
    if (only.empty()) std::puts(say("使用：cerdr call <功能> [--输入 值]... --wait").c_str());
    return 0;
}

// 把命令行中的文字转换为定义要求的类型
Json parse(const std::string& type, const std::string& name, const std::string& value) {
    if (type == "string") return value;
    // 相对路径以运行命令时的目录为准
    if (type == "path") {
        std::string p = std::filesystem::absolute(expandHome(value)).lexically_normal().string();
        while (p.size() > 1 && p.ends_with('/')) p.pop_back();
        return p;
    }
    if (type == "bool" && (value == "true" || value == "false")) return value == "true";
    if (type == "path[]" || type == "string[]") return Json::array({parse(type.substr(0, type.size() - 2), name, value)});
    const Json v = Json::parse(value, nullptr, false);
    if (v.is_discarded()) throw UsageError(say("--{} 的值应为 {}", name, type));
    return v;
}

int report(const Json& result) {
    std::printf("%s\n", result.dump(2, ' ', false, Json::error_handler_t::replace).c_str());
    const std::string status = result.value("status", "");
    return status == "completed" ? 0 : status == "cancelled" ? 3 : 1;
}

int call(const std::vector<std::string>& args, const Json& functions, const SendRequest& request) {
    if (args.empty()) throw UsageError(say("缺少功能的名称"));
    Json definition, input = Json::object(), p{{"function", args[0]}};
    for (const Json& f : functions)
        if (f.value("id", "") == args[0]) definition = f;
    if (definition.is_null()) throw std::runtime_error(say("没有功能 {}，用 cerdr functions 查看可以使用的", args[0]));
    bool wait = false;
    for (std::size_t i = 1; i < args.size(); ++i) {
        if (!args[i].starts_with("--")) throw UsageError(say("不认识 {}，输入应写作 --名称 值", args[i]));
        const auto eq = args[i].find('=');
        const std::string name = args[i].substr(2, eq == std::string::npos ? eq : eq - 2);
        if (name == "wait") {
            wait = true;
            continue;
        }
        const Json field = definition["input"].value(name, Json::object());
        const std::string type = name == "with" ? "string" : field.value("type", "string");
        std::string value;
        if (eq != std::string::npos)
            value = args[i].substr(eq + 1);
        else if (type == "bool" && (i + 1 == args.size() || args[i + 1].starts_with("--")))
            value = "true";
        else if (i + 1 < args.size())
            value = args[++i];
        else
            throw UsageError(say("--{} 缺少值", name));
        if (name == "with")
            p["with"] = value;
        else if (Json v = parse(type, name, value); v.is_array() && input.contains(name))
            input[name].insert(input[name].end(), v.begin(), v.end());  // 数组可以重复写
        else
            input[name] = std::move(v);
    }
    p["input"] = std::move(input);
    p["folder"] = std::filesystem::current_path().string();
    if (const char* term = std::getenv("CERDR_TERM"); term && *term) p["term"] = term;
    const std::string id = request("call.start", std::move(p)).value("call", "");
    std::printf("%s\n", id.c_str());
    std::fflush(stdout);  // 等待期间就能看到编号
    return wait ? report(request("call.wait", {{"call", id}})) : 0;
}

// 供 Claude Code 阅读的说明
int skill(const std::vector<std::string>& args, const SendRequest& request) {
    if (args.size() > 1 || (args.size() == 1 && args[0] != "install" && args[0] != "remove"))
        throw UsageError(say("用法：{}", "cerdr skill [install|remove]"));
    const Json g = args.empty() ? request("guide.get", Json::object()) : request("guide.answer", {{"choice", args[0]}});
    const std::string file = g.value("file", "");
    if (!g.value("available", false))
        std::puts(say("没有找到 Claude Code").c_str());
    else if (!g.value("installed", false))
        std::puts(say("没有安装。安装后写入 {}", file).c_str());
    else
        std::puts((g.value("edited", false) ? say("已经安装：{}（其中有你的修改）", file) : say("已经安装：{}", file)).c_str());
    for (const Json& f : g["functions"])
        std::printf("  %s %s\n", f.value("approved", false) ? "✓" : "·", say("{}（{}）", f.value("title", ""), f.value("id", "")).c_str());
    return 0;
}

// Claude Code 修改文件之前，先在窗口中显示对比
int confirm(const std::vector<std::string>& args, const SendRequest& request) {
    if (args.size() > 1 || (args.size() == 1 && args[0] != "on" && args[0] != "off"))
        throw UsageError(say("用法：{}", "cerdr confirm [on|off]"));
    const Json c = args.empty() ? request("confirm.get", Json::object()) : request("confirm.set", {{"on", args[0] == "on"}});
    if (!c.value("available", false))
        std::puts(say("没有找到 Claude Code").c_str());
    else
        std::puts((!c.value("on", false) ? say("没有开启") : args.empty() ? say("已经开启") : say("已经开启，在新打开的终端里有效")).c_str());
    return 0;
}

// 一个 layout 中各个 mod 用的样式和写错的地方，默认是正在使用的 layout
int styles(const std::vector<std::string>& args, const SendRequest& request) {
    const bool reset = !args.empty() && args[0] == "reset";
    if (args.size() > (reset ? 3 : 1) || (reset && args.size() < 2)) throw UsageError(say("用法：cerdr styles [<layout>]，或者 cerdr styles reset <mod> [<layout>]"));
    Json of = Json::object();
    if (args.size() == (reset ? 3 : 1)) of["layout"] = args.back();
    if (reset) {
        of["mod"] = args[1];
        request("style.reset", of);
        std::puts(say("已经收起来，可以在 cerdr 的样式列表中换回去").c_str());
        return 0;
    }
    const Json r = request("style.check", of);
    const std::string layout = r.value("layout", ""), current = r.value("current", layout);
    std::puts(say("layout：{}（{}）", layout, r.value("folder", "")).c_str());
    if (layout != current) std::puts(say("用户现在用的是 {}，切换到 {} 以后才能看到这些样式", current, layout).c_str());
    const std::map<std::string, std::string> from{{"layout", say("layout 自带")}, {"user", say("用户选用")}, {"settings", say("写在 settings.json")}};
    for (const Json& m : r["mods"]) {
        std::printf("%s\t%s", m.value("id", "").c_str(), from.at(m.value("from", "")).c_str());
        if (const std::string icon = m.value("icon", ""); !icon.empty()) std::printf("\t%s", say("图标 {}", icon).c_str());
        for (const auto& [name, v] : m["options"].items()) std::printf("\t%s=%s", name.c_str(), v.dump().c_str());
        std::printf("\n");
        for (const auto& [name, v] : m["parts"].items()) std::printf("\t%s %s\n", name.c_str(), v.dump().c_str());
    }
    for (const Json& p : r["problems"]) std::puts(say("有问题：{}", p.get<std::string>()).c_str());
    if (r["problems"].empty()) std::puts(say("没有问题").c_str());
    return r["problems"].empty() ? 0 : 1;
}

}  // namespace

int functionCommand(const std::string& command, const std::vector<std::string>& args, const SendRequest& request) {
    try {
        if (command == "functions" || command == "call") {
            const Json functions = request("catalog.get", Json::object())["functions"];
            return command == "call" ? call(args, functions, request) : list(args, functions);
        }
        if (command == "skill") return skill(args, request);
        if (command == "confirm") return confirm(args, request);
        if (command == "styles") return styles(args, request);
        if (args.size() != 1) throw UsageError(say("用法：cerdr {} <调用编号>", command));
        const Json r = request("call." + command, {{"call", args[0]}});
        return command == "wait" ? report(r) : 0;
    } catch (const UsageError& e) {
        std::fprintf(stderr, "cerdr: %s\n", e.what());
        return 2;
    }
}

}  // namespace cerdr
