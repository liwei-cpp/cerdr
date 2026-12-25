#include "server/agent_guide.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>

namespace fs = std::filesystem;

namespace cerdr {
namespace {

// Claude Code 只读取描述的前 1536 个字符
constexpr std::size_t kMaxTitles = 900;

std::string render(const std::string& titles, const std::string& list) {
    const std::string description =
        "在 cerdr 的终端里请用户查看内容或给出意见，并取得结果。用户要求查看、审阅或确认时使用，例如“改完让我看一下”。"
        "可以做的事：" + titles + "。只在环境变量 CERDR_TERM 有值时可用。";
    return "---\nname: cerdr\ndescription: " + Json(description).dump(-1, ' ', false, Json::error_handler_t::replace) +
           R"(
---

# 使用 cerdr 的功能

你的终端由 cerdr 管理。它的窗口可以向用户展示内容，并把用户的意见交给你。
只在环境变量 `CERDR_TERM` 有值时使用，没有值时忽略这份说明。

## 什么时候使用

用户要求查看、审阅或确认时使用，例如“改完让我看一下”。用户没有要求时不要打开，以免打扰。

## 怎样使用

1. 运行 `cerdr functions`，查看现在可以使用的功能以及它们的输入和结果，选择合适的一个。
   不需要关心由哪个 mod 提供，这由用户决定。
2. 运行 `cerdr call <功能> --<输入> <值> --wait`。第一行输出是调用编号，用户完成后输出 JSON 格式的结果。
   用户可能很久以后才处理，因此要在后台运行这条命令（`run_in_background`），结束时你会得到通知，不要反复检查。
3. 查看结果中的 `status`：
   - `completed`：用户已经完成，按 `output` 中的意见继续工作。其中没有意见时，表示用户没有异议。
   - `cancelled`：用户关闭了面板，没有给出意见。不要重复打开，在对话中询问用户。
   - `failed`：没有成功，`message` 是原因。

等待的命令被中断后，用 `cerdr wait <调用编号>` 继续等。找不到 `cerdr` 命令时使用 `"$CERDR_CLI"`。

## 可以使用的功能
)" + list;
}

std::optional<std::string> readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

std::string replaceFile(const std::string& path, const std::string& content) {
    std::error_code ec;
    const fs::path folder = fs::path(path).parent_path();
    if (content.empty()) {
        fs::remove(path, ec);
        if (ec) return "无法删除 " + path + "：" + ec.message();
        std::error_code ignored;
        fs::remove(folder, ignored);  // 其中还有别的文件时不会删除
        return {};
    }
    fs::create_directories(folder, ec);
    const std::string temporary = path + ".new";
    std::ofstream out(temporary, std::ios::binary);
    out << content;
    out.close();
    if (!out) return "无法写入 " + path;
    fs::rename(temporary, path, ec);
    return ec ? "无法写入 " + path + "：" + ec.message() : "";
}

}  // namespace

AgentGuide::AgentGuide(uv_loop_t* loop, Hub& hub, Catalog& catalog, std::string agentDir, std::string stateFile)
    : loop_(loop), hub_(hub), catalog_(catalog), agentDir_(std::move(agentDir)),
      file_(agentDir_ + "/skills/cerdr/SKILL.md"), stateFile_(std::move(stateFile)) {
    if (std::ifstream in(stateFile_); in) state_ = Json::parse(in, nullptr, false);
    if (!state_.is_object()) state_ = Json::object();
    for (const char* list : {"approved", "declined"})
        if (!state_.contains(list) || !state_[list].is_object()) state_[list] = Json::object();

    hub.onLocalRequest("guide.get", [this](const Request& r) {
        inTurn([this, r](Step done) {
            check([this, r, done] {
                r.ok(describe());
                done();
            });
        });
    });
    hub.onLocalRequest("guide.answer", [this](const Request& r) { answer(r); });
    const auto again = [this] { inTurn([this](Step done) { check(done); }); };
    catalog.onChanged(again);
    again();
}

// ---- 内容 ----

std::vector<AgentGuide::Function> AgentGuide::functions() const {
    std::vector<Function> out;
    const CatalogData& data = catalog_.data();
    for (const auto& [id, f] : data.functions) {
        if (!flag(f, "agent") || flag(f, "builtin")) continue;
        const auto providers = catalog_.choices().providers(id);
        if (providers.empty() || !providers[0]->inWorkspace()) continue;
        std::string example = "cerdr call " + id;
        for (const auto& [name, input] : f["input"].items())
            if (flag(input, "required")) example += " --" + name + " <" + text(input, "type") + ">";
        out.push_back({id, text(f, "title"), text(f, "description"), providers[0]->title, example + " --wait"});
    }
    return out;
}

bool AgentGuide::agreed(const Function& f, const char* list) const { return text(state_[list], f.id.c_str()) == f.text(); }

std::string AgentGuide::wanted() const {
    std::string titles, list;
    for (const Function& f : functions()) {
        if (!agreed(f, "approved")) continue;
        if (titles.size() < kMaxTitles) titles += (titles.empty() ? "" : "、") + f.title;
        list += "\n### " + f.title + "（`" + f.id + "`）\n\n" + f.description + "\n\n`" + f.example + "`\n";
    }
    return list.empty() ? "" : render(titles, list);
}

// 用户回答的是他看到的内容，这期间可能又有变化
std::string AgentGuide::revision() const {
    std::string all;
    for (const Function& f : functions()) all += f.id + '\n' + f.text() + '\n';
    return std::to_string(std::hash<std::string>{}(all));
}

Json AgentGuide::describe() const {
    Json list = Json::array();
    for (const Function& f : functions())
        list.push_back({{"id", f.id}, {"title", f.title}, {"description", f.description}, {"mod", f.mod},
                        {"approved", agreed(f, "approved")}});
    return {{"agent", "Claude Code"}, {"available", installed_}, {"file", file_}, {"ask", ask_}, {"functions", list},
            {"installed", current_.has_value()}, {"edited", current_ && *current_ != text(state_, "written")},
            {"revision", revision()}};
}

// ---- 检查和写入 ----

void AgentGuide::check(Step done) {
    struct Found {
        bool installed = false;
        std::optional<std::string> content;
    };
    auto found = std::make_shared<Found>();
    background(
        [found, dir = agentDir_, file = file_] {
            std::error_code ec;
            found->installed = fs::is_directory(dir, ec);
            if (found->installed) found->content = readFile(file);
        },
        [this, found, done] {
            installed_ = found->installed;
            current_ = std::move(found->content);
            decide(done);
        });
}

void AgentGuide::decide(Step done) {
    const auto finished = [this, done] {
        announce();
        done();
    };
    ask_ = false;
    // 安全模式中看不到用户的 mod，不能据此认为它们已经卸载
    if (!installed_ || catalog_.safe()) return finished();
    const std::string written = text(state_, "written");
    if (!current_ && !written.empty()) {  // 用户删除了文件，不再写回去
        state_["declined"].update(state_["approved"]);
        state_["approved"] = Json::object();
        state_["written"] = "";
        saveState();
    }
    const auto known = functions();
    const bool isNew = std::ranges::any_of(
        known, [&](const Function& f) { return !agreed(f, "approved") && !agreed(f, "declined"); });
    const std::string content = wanted();
    const bool edited = current_ && *current_ != written;
    ask_ = !flag(state_, "never") && (isNew || (edited && content != written && content != text(state_, "kept")));
    if (edited || content == current_.value_or("")) return finished();
    write(content, [finished](const std::string&) { finished(); });
}

void AgentGuide::write(const std::string& content, std::function<void(const std::string&)> done) {
    auto error = std::make_shared<std::string>();
    background([error, content, file = file_] { *error = replaceFile(file, content); },
               [this, error, content, done] {
                   if (error->empty()) {
                       state_["written"] = content;
                       current_ = content.empty() ? std::nullopt : std::optional(content);
                       saveState();
                   }
                   done(*error);
               });
}

void AgentGuide::answer(const Request& r) {
    const std::string choice = text(r.params, "choice");
    if (choice != "install" && choice != "later" && choice != "never" && choice != "remove")
        throw RequestError("bad_request", "choice 应为 install、later、never 或 remove");
    inTurn([this, r, choice](Step done) {
        check([this, r, choice, done] {
            const auto refuse = [&](const char* code, const std::string& message) {
                r.fail(code, message);
                done();
            };
            if (!installed_) return refuse("no_agent", "没有找到 Claude Code 的设置目录 " + agentDir_);
            if (catalog_.safe()) return refuse("unsupported", "安全模式中不能修改");
            if (r.params.contains("revision") && text(r.params, "revision") != revision())
                return refuse("changed", "功能刚刚有变化，请重新查看");
            if (choice == "remove" && current_ && *current_ != text(state_, "written"))
                return refuse("edited", "你修改过 " + file_ + "，请自己删除");
            for (const Function& f : functions()) {
                if (choice == "install" || choice == "remove") {
                    state_["approved"].erase(f.id);
                    state_["declined"].erase(f.id);
                }
                if (choice == "install")
                    state_["approved"][f.id] = f.text();
                else if (!agreed(f, "approved"))
                    state_["declined"][f.id] = f.text();
            }
            if (choice == "remove") state_["approved"] = Json::object();
            state_["never"] = choice == "never";
            state_["kept"] = choice == "later" || choice == "never" ? wanted() : "";
            saveState();
            ask_ = false;
            const auto finished = [this, r, done](const std::string& error) {
                if (error.empty())
                    r.ok(describe());
                else
                    r.fail("failed", error);
                announce();
                done();
            };
            if (choice == "install" || choice == "remove")
                write(wanted(), finished);
            else
                finished("");
        });
    });
}

// ---- 工作线程 ----

void AgentGuide::inTurn(std::function<void(Step)> step) {
    steps_.push_back(std::move(step));
    if (!busy_) next();
}

void AgentGuide::next() {
    busy_ = !steps_.empty();
    if (!busy_) return;
    const auto step = std::move(steps_.front());
    steps_.pop_front();
    step([this] { next(); });
}

void AgentGuide::background(Step work, Step then) {
    struct Work {
        uv_work_t req;
        Step work, then;
    };
    auto* w = new Work{{}, std::move(work), std::move(then)};
    w->req.data = w;
    uv_queue_work(
        loop_, &w->req, [](uv_work_t* r) { static_cast<Work*>(r->data)->work(); },
        [](uv_work_t* r, int) {
            const std::unique_ptr<Work> w(static_cast<Work*>(r->data));
            w->then();
        });
}

void AgentGuide::saveState() const {
    std::error_code ec;
    fs::create_directories(fs::path(stateFile_).parent_path(), ec);
    const std::string temporary = stateFile_ + ".new";
    std::ofstream(temporary) << state_.dump(2, ' ', false, Json::error_handler_t::replace) << '\n';
    fs::rename(temporary, stateFile_, ec);
}

void AgentGuide::announce() {
    Json now = describe();
    if (now == announced_) return;
    announced_ = now;
    now["t"] = "guide.changed";
    hub_.broadcast(now);
}

}  // namespace cerdr
