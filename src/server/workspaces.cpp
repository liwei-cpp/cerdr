#include "server/workspaces.h"

#include <algorithm>

#include "common/address.h"
#include "common/paths.h"
#include "server/status.h"

namespace cerdr {
namespace {

const std::string kTerminal = "terminal.open";
const char* const kSizeKeys[] = {"cols", "rows", "cellWidth", "cellHeight"};

Json sizeOf(const Json& p) {
    Json s = Json::object();
    for (const char* k : kSizeKeys)
        if (p.contains(k)) s[k] = p[k];
    return s;
}

}  // namespace

// 按 layout 逐个准备面板；终端需要等程序启动
struct Workspaces::Building {
    Request request;
    Workspace workspace;
    std::vector<Json> rest;  // 还没有处理的面板，格式与 layout 中相同
    bool started = false;    // 已经有一个终端
};

Json Workspaces::Panel::describe() const {
    return {{"panel", id}, {"function", function}, {"mod", mod}, {"area", area},
            {"size", size}, {"input", input}, {"state", state}, {"call", call}, {"asks", asks}};
}

Json Workspaces::Workspace::describe() const {
    Json list = Json::array();
    for (const Panel& p : panels) list.push_back(p.describe());
    return {{"workspace", id}, {"name", name}, {"folder", folder}, {"project", git.project}, {"repo", git.repo},
            {"panels", list}};
}

bool Workspaces::Workspace::hasTerminal() const {
    return std::ranges::any_of(panels, [](const Panel& p) { return !p.term.empty(); });
}

Workspaces::Workspaces(Hub& hub, const Catalog& catalog, Files& files)
    : hub_(hub), catalog_(catalog), files_(files) {
    files.onGitChanged([this](const std::string& folder, const GitPlace& git) {
        for (Workspace& w : workspaces_) {
            if (w.folder != folder || w.hasTerminal() || w.git == git) continue;
            w.git = git;
            publish(w);
        }
    });
    hub.onLocalRequest("workspace.create", [this](const Request& r) { create(r); });
    hub.onLocalRequest("workspace.list", [this](const Request& r) {
        Json list = Json::array();
        for (const Workspace& w : workspaces_) list.push_back(w.describe());
        r.ok({{"workspaces", list}, {"current", current_}});
    });
    hub.onLocalRequest("workspace.select", [this](const Request& r) {
        current_ = find(r.params).id;
        r.ok();
    });
    hub.onLocalRequest("workspace.rename", [this](const Request& r) {
        Workspace& w = find(r.params);
        w.name = cleanText(text(r.params, "name"), 60);
        publish(w);
        r.ok(w.describe());
    });
    hub.onLocalRequest("workspace.close", [this](const Request& r) { close(r); });
    hub.onLocalRequest("panel.open", [this](const Request& r) { openPanel(r); });
    hub.onLocalRequest("panel.close", [this](const Request& r) { closePanel(r); });
    hub.onLocalRequest("panel.restart", [this](const Request& r) { restart(r); });
    hub.onLocalRequest("panel.save", [this](const Request& r) {
        const auto [w, i] = findPanel(text(r.params, "panel"));
        w->panels[i].state = r.params.contains("state") ? r.params["state"] : Json();
        r.ok();
    });
    hub.onEvent([this](const Json& e) { onEvent(e); });
}

// ---- 新建 ----

void Workspaces::create(const Request& r) {
    auto b = std::make_shared<Building>(Building{r, {}, {}});
    b->workspace.id = "w" + std::to_string(nextWorkspace_++);
    b->workspace.name = cleanText(text(r.params, "name"), 60);
    b->workspace.folder = text(r.params, "folder", "~");
    const std::string function = text(r.params, "function"), mod = text(r.params, "mod");
    if (!function.empty() || !mod.empty()) {  // 指定了主体，不使用 layout
        if (choose(function, mod).perWindow())
            throw RequestError("bad_request", "整个窗口共用的 mod 不能作为工作区的主体");
        b->rest = {{{"function", function}, {"mod", mod}, {"area", "main"}}};
        if (const auto it = r.params.find("input"); it != r.params.end() && it->is_object()) b->rest[0]["input"] = *it;
        b->rest[0]["call"] = text(r.params, "call");
    } else if (const auto it = catalog_.data().layout.find("workspace"); it != catalog_.data().layout.end()) {
        b->rest.assign(it->begin(), it->end());
    }
    ++starting_;  // 整个过程中出现的终端都可能属于它
    buildNext(b);
}

void Workspaces::buildNext(const std::shared_ptr<Building>& b) {
    while (!b->rest.empty()) {
        const Json entry = b->rest.front();
        b->rest.erase(b->rest.begin());
        Panel panel;
        try {
            const std::string function = text(entry, "function");
            const Mod& mod = choose(function, text(entry, "mod"));
            panel = makePanel(function, mod);
        } catch (const RequestError&) {
            continue;  // layout 提到的 mod 没有安装
        }
        panel.area = text(entry, "area", panel.area);
        panel.size = num(entry, "size", panel.size);
        if (panel.function != kTerminal) {
            if (entry.contains("input")) panel.input = entry["input"];
            setCall(panel, text(entry, "call"));
            b->workspace.panels.push_back(std::move(panel));
            continue;
        }
        // 用户选择的程序在第一个终端里运行，其余的打开 shell
        Json p = sizeOf(b->request.params);
        p["cwd"] = b->workspace.folder;
        if (b->request.params.contains("machine")) p["machine"] = b->request.params["machine"];
        if (!b->started) {
            for (const char* k : {"command", "argv", "attach"})
                if (b->request.params.contains(k)) p[k] = b->request.params[k];
        }
        return startTerminal(b->request, std::move(p),
                             [this, b, panel](const std::string& term, const RequestError* e) mutable {
                                 if (e && !b->started) {
                                     --starting_;
                                     b->request.fail(e->code, e->what());
                                     return adopt();
                                 }
                                 if (!e) {
                                     b->started = true;
                                     panel.term = term;
                                     panel.input = {{"term", term}};
                                     b->workspace.panels.push_back(std::move(panel));
                                 }
                                 buildNext(b);
                             });
    }
    finishBuilding(b);
}

void Workspaces::finishBuilding(const std::shared_ptr<Building>& b) {
    Workspace& w = b->workspace;
    // 准备其它面板时，先启动的程序可能已经结束
    std::erase_if(w.panels, [&](const Panel& p) { return !p.term.empty() && !terms_.contains(p.term); });
    if (const auto it = std::ranges::find_if(w.panels, [](const Panel& p) { return !p.term.empty(); });
        it != w.panels.end())
        w.folder = text(terms_[it->term], "cwd", w.folder);
    if (!w.hasTerminal()) {
        w.folder = expandHome(w.folder);
        w.git = files_.git(w.folder);
    }
    add(w);
    b->request.ok(w.describe());
    --starting_;
    adopt();
}

void Workspaces::startTerminal(const Request& r, Json params,
                               std::function<void(const std::string&, const RequestError*)> done) {
    ++starting_;
    hub_.call(r.clientSerial(), "term.create", std::move(params),
              [this, done = std::move(done)](const Json& info, const RequestError* e) {
                  const std::string term = e ? "" : text(info, "term");
                  if (!e) terms_[term] = info;
                  done(term, e);
                  --starting_;
                  adopt();
              });
}

// 不是由工作区启动的终端，例如从命令行打开的，各自得到一个工作区
void Workspaces::adopt() {
    if (starting_ > 0) return;
    for (const auto& [term, info] : terms_) {
        if (owned(term)) continue;
        const auto mods = catalog_.data().providers(kTerminal);
        if (mods.empty()) return;
        Workspace w;
        w.id = "w" + std::to_string(nextWorkspace_++);
        w.folder = text(info, "cwd");
        Panel p = makePanel(kTerminal, *mods.front());
        p.term = term;
        p.input = {{"term", term}};
        w.panels.push_back(std::move(p));
        add(std::move(w));
    }
}

void Workspaces::add(Workspace w) {
    workspaces_.push_back(std::move(w));
    publish(workspaces_.back());
}

// ---- 面板 ----

const Mod& Workspaces::choose(const std::string& function, const std::string& mod) const {
    const CatalogData& data = catalog_.data();
    if (!mod.empty()) {
        if (const Mod* m = data.mod(mod)) return *m;
        throw RequestError("no_mod", "没有安装 " + mod);
    }
    const auto mods = data.providers(function);
    if (mods.empty()) throw RequestError("no_provider", "没有 mod 提供 " + function);
    return *mods.front();
}

Workspaces::Panel Workspaces::makePanel(const std::string& function, const Mod& mod) {
    Panel p;
    p.id = "p" + std::to_string(nextPanel_++);
    // 直接打开终端 mod 时，与通过功能打开相同
    p.function = function.empty() && mod.canProvide(kTerminal) ? kTerminal : function;
    p.mod = mod.id;
    const Placement place = catalog_.data().place(p.function, mod);
    p.area = place.area;
    p.size = place.size;
    return p;
}

void Workspaces::setCall(Panel& p, const std::string& call) const {
    p.call = call;
    const auto f = catalog_.data().functions.find(p.function);
    p.asks = call.empty() || f == catalog_.data().functions.end() ? "" : text(f->second, "title");
}

void Workspaces::openPanel(const Request& r) {
    const Mod& mod = choose(text(r.params, "function"), text(r.params, "mod"));
    Panel panel = makePanel(text(r.params, "function"), mod);
    if (r.params.contains("input") && r.params["input"].is_object()) panel.input = r.params["input"];
    setCall(panel, text(r.params, "call"));
    // 整个窗口共用的面板由窗口自己保存
    if (mod.perWindow()) {
        Json d = panel.describe();
        d["scope"] = "window";
        return r.ok(std::move(d));
    }
    Workspace& w = find(r.params);
    if (panel.function == kTerminal) {
        Json p = sizeOf(r.params);
        p["cwd"] = text(panel.input, "cwd", w.folder);
        if (const std::string command = text(panel.input, "command"); !command.empty()) p["command"] = command;
        // 与工作区中已有的终端在同一台机器上
        for (const Panel& other : w.panels)
            if (const auto a = TermAddr::parse(other.term)) p["machine"] = a->machine();
        return startTerminal(r, std::move(p),
                             [this, r, panel, id = w.id](const std::string& term, const RequestError* e) mutable {
                                 if (e) return r.fail(e->code, e->what());
                                 const auto it = std::ranges::find(workspaces_, id, &Workspace::id);
                                 if (it == workspaces_.end())  // 期间被关闭，终端会得到自己的工作区
                                     return r.fail("unknown_workspace", "工作区已关闭");
                                 panel.term = term;
                                 panel.input = {{"term", term}};
                                 it->panels.push_back(std::move(panel));
                                 publish(*it);
                                 r.ok(it->describe()["panels"].back());
                             });
    }
    const auto same = std::ranges::find(w.panels, mod.id, &Panel::mod);
    if (!mod.multiple && same != w.panels.end()) {
        // 有人在等结果时，用户再次打开的是同一个面板，不能换成别的内容
        if (same->call.empty() || !panel.call.empty()) {
            same->input = panel.input;
            same->function = panel.function;
            setCall(*same, panel.call);
            publish(w);
        }
        return r.ok(w.describe()["panels"][static_cast<std::size_t>(same - w.panels.begin())]);
    }
    w.panels.push_back(std::move(panel));
    publish(w);
    r.ok(w.describe()["panels"].back());
}

void Workspaces::closePanel(const Request& r) {
    const auto [w, i] = findPanel(text(r.params, "panel"));
    const std::string term = w->panels[i].term;
    if (term.empty()) {
        removePanel(*w, i);
        return r.ok();
    }
    // 终端面板在程序真正结束后消失
    hub_.call(0, "term.close", {{"term", term}}, [](const Json&, const RequestError*) {});
    r.ok();
}

void Workspaces::close(const Request& r) {
    Workspace& w = find(r.params);
    std::vector<std::string> terms, calls;
    for (const Panel& p : w.panels) {
        if (!p.term.empty()) terms.push_back(p.term);
        if (!p.call.empty()) calls.push_back(p.call);
    }
    std::erase_if(w.panels, [](const Panel& p) { return p.term.empty(); });
    if (terms.empty()) {
        hub_.broadcast({{"t", "workspace.closed"}, {"workspace", w.id}});
        std::erase_if(workspaces_, [id = w.id](const Workspace& x) { return x.id == id; });
    } else {
        publish(w);
    }
    for (const auto& term : terms)
        hub_.call(0, "term.close", {{"term", term}}, [](const Json&, const RequestError*) {});
    r.ok();
    dropCalls(calls);
}

// 在同一个面板里重新运行已结束的程序
void Workspaces::restart(const Request& r) {
    const std::string panel = text(r.params, "panel");
    const auto [w, i] = findPanel(panel);
    const std::string old = w->panels[i].term;
    const auto info = terms_.find(old);
    if (old.empty() || info == terms_.end() || !info->second.contains("exit"))
        throw RequestError("not_ended", "程序还没有结束");
    Json p = sizeOf(r.params);
    p["machine"] = TermAddr::parse(old)->machine();
    for (const char* k : {"command", "cwd", "name"}) p[k] = info->second[k];
    startTerminal(r, std::move(p), [this, r, panel, old](const std::string& term, const RequestError* e) {
        if (e) return r.fail(e->code, e->what());
        try {
            const auto [w, i] = findPanel(panel);
            w->panels[i].term = term;
            w->panels[i].input = {{"term", term}};
            publish(*w);
            r.ok(w->describe());
        } catch (const RequestError& gone) {
            return r.fail(gone.code, gone.what());
        }
        hub_.call(0, "term.close", {{"term", old}}, [](const Json&, const RequestError*) {});
    });
}

// ---- 终端的变化 ----

void Workspaces::onEvent(const Json& e) {
    const std::string type = text(e, "t");
    if (type == "term.info") {
        terms_[text(e, "term")] = e;
        adopt();
    } else if (type == "term.exit") {
        if (!flag(e, "kept")) termEnded(text(e, "term"));
    } else if (type == "machine.offline") {
        std::vector<std::string> gone;
        for (const auto& [term, info] : terms_)
            if (TermAddr::parse(term)->machine() == text(e, "machine")) gone.push_back(term);
        for (const auto& term : gone) termEnded(term);
    }
}

void Workspaces::termEnded(const std::string& term) {
    const auto info = terms_.extract(term);
    for (Workspace& w : workspaces_) {
        const auto it = std::ranges::find(w.panels, term, &Panel::term);
        if (it == w.panels.end()) continue;
        if (info) {
            w.folder = text(info.mapped(), "cwd", w.folder);
            w.git = {text(info.mapped(), "repo"), text(info.mapped(), "branch"), text(info.mapped(), "project")};
        }
        return removePanel(w, static_cast<std::size_t>(it - w.panels.begin()));
    }
}

// 最后一个面板关闭时，工作区随之关闭
void Workspaces::removePanel(Workspace& w, std::size_t index) {
    const std::string call = w.panels[index].call;
    w.panels.erase(w.panels.begin() + static_cast<std::ptrdiff_t>(index));
    if (!w.panels.empty()) {
        publish(w);
    } else {
        hub_.broadcast({{"t", "workspace.closed"}, {"workspace", w.id}});
        workspaces_.remove_if([id = w.id](const Workspace& x) { return x.id == id; });
    }
    if (!call.empty()) dropCalls({call});
}

// 在工作区已经更新之后调用：收到通知的一方可能马上打开新的面板
void Workspaces::dropCalls(const std::vector<std::string>& calls) {
    for (const auto& c : calls)
        if (callDropped_) callDropped_(c);
}

// ---- 供功能调用使用 ----

std::string Workspaces::of(const std::string& term) const {
    if (term.empty()) return {};
    for (const Workspace& w : workspaces_)
        if (std::ranges::find(w.panels, term, &Panel::term) != w.panels.end()) return w.id;
    return {};
}

std::string Workspaces::current() const {
    if (exists(current_)) return current_;
    return workspaces_.empty() ? "" : workspaces_.back().id;
}

bool Workspaces::exists(const std::string& id) const {
    return std::ranges::find(workspaces_, id, &Workspace::id) != workspaces_.end();
}

void Workspaces::release(const std::string& panel) {
    for (Workspace& w : workspaces_)
        for (Panel& p : w.panels)
            if (p.id == panel && !p.call.empty()) {
                setCall(p, "");
                return publish(w);
            }
}

// ---- 查找 ----

Workspaces::Workspace& Workspaces::find(const Json& p) {
    const auto it = std::ranges::find(workspaces_, text(p, "workspace"), &Workspace::id);
    if (it == workspaces_.end()) throw RequestError("unknown_workspace", "没有工作区 " + text(p, "workspace"));
    return *it;
}

std::pair<Workspaces::Workspace*, std::size_t> Workspaces::findPanel(const std::string& id) {
    for (Workspace& w : workspaces_)
        if (const auto it = std::ranges::find(w.panels, id, &Panel::id); it != w.panels.end())
            return {&w, static_cast<std::size_t>(it - w.panels.begin())};
    throw RequestError("unknown_panel", "没有面板 " + id);
}

bool Workspaces::owned(const std::string& term) const {
    return std::ranges::any_of(workspaces_, [&](const Workspace& w) {
        return std::ranges::find(w.panels, term, &Panel::term) != w.panels.end();
    });
}

void Workspaces::publish(const Workspace& w) {
    Json e = w.describe();
    e["t"] = "workspace.info";
    hub_.broadcast(e);
}

}  // namespace cerdr
