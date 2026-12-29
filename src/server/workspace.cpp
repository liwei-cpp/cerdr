#include "server/workspace.h"

#include <algorithm>

#include "common/address.h"

namespace cerdr {

namespace {

// 要保存的内容只在这里列出，保存和读回都用它。以后增加的写在 later 中，原来保存的文件里没有
template <class P, class F, class G>
void panelFields(P& p, F field, G later) {
    field("panel", p.id);
    field("function", p.function);
    field("mod", p.mod);
    field("wanted", p.wanted);
    field("area", p.area);
    field("states", p.states);
    later("requests", p.requests);
}
template <class W, class F, class G>
void workspaceFields(W& w, F field, G later) {
    field("workspace", w.id);
    field("name", w.name);
    field("folder", w.folder);
    field("layout", w.layout);
    field("basis", w.basis);
    field("main", w.main);
    field("adjusted", w.adjusted);
    field("local", w.local);
    later("worktrees", w.worktrees);
}

auto writeTo(Json& to) {
    return [&to](const char* key, const auto& value) { to[key] = value; };
}
auto readFrom(const Json& from) {
    return [&from](const char* key, auto& value) { from.at(key).get_to(value); };
}
auto readIfPresent(const Json& from) {
    return [&from](const char* key, auto& value) { if (from.contains(key)) from.at(key).get_to(value); };
}

// 终端中可以恢复的部分
Json savedTerminal(const Json& info) {
    Json t = Json::object();
    for (const char* k : {"cwd", "command", "name", "cols", "rows", "resume"}) t[k] = info.value(k, Json());
    const Json status = info.value("status", Json());
    const std::string state = status.is_object() ? text(status, "state") : "";
    t["interrupted"] = state == "working" || state == "blocked" || state == "interrupted";
    return t;
}

}  // namespace

// ---- 面板 ----

Json Panel::describe() const {
    const auto state = states.find(mod);
    return {{"panel", id}, {"function", function}, {"mod", mod}, {"input", input}, {"requests", requests}, {"keeps", keeps},
            {"state", state != states.end() ? state->second : Json()}, {"call", call}, {"caller", caller}, {"asks", asks},
            {"titled", false}, {"switchable", switchable}, {"confirms", confirms}};
}

void Panel::show(const std::string& terminal) {
    term = terminal;
    input = {{"term", terminal}};
}

// ---- 工作区 ----

void Workspace::insert(Panel p, const Arrangement::Room& room) {
    arrangement.place(p.id, p.function, p.mod, p.area, room);
    panels.push_back(std::move(p));
}

void Workspace::insertMain(Panel p) {
    arrangement.placeMain(p.id, p.function, p.mod);
    main = p.id;
    panels.push_back(std::move(p));
}

void Workspace::take(std::size_t index) {
    arrangement.remove(panels[index].id);
    panels.erase(panels.begin() + static_cast<std::ptrdiff_t>(index));
}

Json Workspace::describe(const Panel& p) const {
    Json d = p.describe();
    // 单独占满工作区时不需要标题栏，例如终端和 PDF 阅读器，除非能在上面换用别的 mod
    d["titled"] = panels.size() > 1 || p.switchable;
    return d;
}

Json Workspace::describe() const {
    Json list = Json::array();
    for (const Panel& p : panels) list.push_back(describe(p));
    return {{"workspace", id}, {"name", name}, {"folder", folder}, {"project", git.project}, {"repo", git.repo},
            {"panels", list}, {"tree", arrangement.describe()}, {"adjusted", adjusted}, {"worktrees", worktrees}};
}

bool Workspace::hasTerminal() const {
    return std::ranges::any_of(panels, [](const Panel& p) { return !p.term.empty(); });
}

bool Workspace::used(Worktree worktree) {
    if (std::ranges::any_of(worktrees, [&](const Worktree& x) { return x.machine == worktree.machine && x.path == worktree.path; }))
        return false;
    worktrees.push_back(std::move(worktree));
    return true;
}

// ---- 保存和读回 ----

Json Workspace::save(const std::map<std::string, Json>& terms) const {
    Workspace kept = *this;
    for (std::size_t i = kept.panels.size(); i-- > 0;) {
        const Panel& p = kept.panels[i];
        // 不恢复有人在等结果的，等它的命令已经结束；也不恢复其它机器上的终端，它们可能还在运行
        const bool lost = !p.term.empty() && (!terms.contains(p.term) || !TermAddr::parse(p.term)->isLocal());
        if (p.call.empty() && !p.confirms && !lost) continue;
        if (p.id == kept.main) kept.main.clear();
        kept.take(i);
    }
    if (kept.panels.empty()) return nullptr;

    Json list = Json::array();
    for (const Panel& p : kept.panels) {
        Json one = Json::object();
        panelFields(p, writeTo(one), writeTo(one));
        if (p.term.empty()) one["input"] = p.input;
        else one["terminal"] = savedTerminal(terms.at(p.term));
        list.push_back(std::move(one));
    }
    Json saved{{"panels", list}, {"arrangement", kept.arrangement.whole()}};
    workspaceFields(kept, writeTo(saved), writeTo(saved));
    return saved;
}

Workspace Workspace::load(const Json& saved, std::vector<std::pair<std::string, Json>>& terminals) {
    Workspace w;
    workspaceFields(w, readFrom(saved), readIfPresent(saved));
    w.arrangement = Arrangement::fromWhole(saved.at("arrangement"));
    for (const Json& one : saved.at("panels")) {
        Panel p;
        panelFields(p, readFrom(one), readIfPresent(one));
        if (one.contains("terminal")) terminals.emplace_back(p.id, one["terminal"]);
        else p.input = one.at("input");
        w.panels.push_back(std::move(p));
    }
    return w;
}

}  // namespace cerdr
