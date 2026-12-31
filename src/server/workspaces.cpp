#include "server/workspaces.h"

#include <algorithm>

#include "common/address.h"
#include "common/paths.h"
#include "common/say.h"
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
    bool main = false;       // 其中只有一个，作为主体
    bool started = false;    // 已经有一个终端
    std::string note{};      // 已经新建，但是有需要告诉用户的
};

Workspaces::Workspaces(Hub& hub, Catalog& catalog, Files& files)
    : hub_(hub), catalog_(catalog), files_(files) {
    files.onGitChanged([this](const std::string& folder, const GitPlace& git) {
        for (Workspace& w : workspaces_) {
            if (w.folder != folder || !w.reads || w.git == git) continue;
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
    hub.onLocalRequest("workspace.worktrees", [this](const Request& r) { listWorktrees(r); });
    hub.onLocalRequest("panel.open", [this](const Request& r) { openPanel(r); });
    hub.onLocalRequest("panel.close", [this](const Request& r) { closePanel(r); });
    hub.onLocalRequest("panel.restart", [this](const Request& r) { restart(r); });
    hub.onLocalRequest("panel.save", [this](const Request& r) {
        const auto [w, i] = findPanel(text(r.params, "panel"));
        // 换成别的 mod 之后，前一个的内容可能才送到
        w->panels[i].states[text(r.params, "mod", w->panels[i].mod)] = r.params.value("state", Json());
        r.ok();
    });
    hub.onLocalRequest("panel.keep", [this](const Request& r) {
        const auto [w, i] = findPanel(text(r.params, "panel"));
        w->panels[i].keeps = flag(r.params, "on");
        r.ok();
    });
    hub.onLocalRequest("panel.move", [this](const Request& r) { movePanel(r); });
    hub.onLocalRequest("workspace.resize", [this](const Request& r) {
        Workspace& w = find(r.params);
        follow(w);
        if (!w.arrangement.resize(r.params.at("path").get<std::vector<std::size_t>>(),
                                  r.params.at("sizes").get<std::vector<double>>(), catalog_.choices().gap()))
            throw RequestError("bad_request", say("布局刚刚变化，没有调整大小"));
        adjusted(w);
        r.ok();
    });
    hub.onLocalRequest("layout.restore", [this](const Request& r) {
        const std::string id = text(r.params, "workspace");
        catalog_.restoreLayout();
        if (const auto w = std::ranges::find(workspaces_, id, &Workspace::id); w != workspaces_.end()) {
            arrangeAgain(*w);
        }
        r.ok();
    });
    hub.onLocalRequest("panel.use", [this](const Request& r) { usePanel(r); });
    hub.onLocalRequest("panel.failed", [this](const Request& r) { panelFailed(r); });
    catalog.onChanged([this] {
        rearrange();
        settle(say("显示它的 mod 已经卸载"));
    });
    hub.onEvent([this](const Json& e) { onEvent(e); });
}

// ---- 新建 ----

void Workspaces::create(const Request& r) {
    auto b = std::make_shared<Building>(Building{r, {}, {}});
    b->workspace.id = "w" + std::to_string(nextWorkspace_++);
    b->workspace.name = cleanText(text(r.params, "name"), 60);
    b->workspace.folder = text(r.params, "folder", "~");
    b->workspace.arrangement = catalog_.choices().arrangement();
    setBasis(b->workspace);
    const std::string function = text(r.params, "function"), mod = text(r.params, "mod");
    if (!function.empty() || !mod.empty()) {  // 指定了主体，不使用 layout
        if (!catalog_.choose(function, mod).inWorkspace())
            throw RequestError("bad_request", say("组成窗口框架的 mod 不能作为工作区的主体"));
        b->main = true;
        b->rest = {{{"function", function}, {"mod", mod}}};
        if (const auto it = r.params.find("input"); it != r.params.end() && it->is_object()) b->rest[0]["input"] = *it;
        b->rest[0]["call"] = text(r.params, "call");
    } else {
        for (const Arrangement::Slot* s : b->workspace.arrangement.slots())
            b->rest.insert(b->rest.end(), static_cast<std::size_t>(std::max(s->open, 0)),
                           {{"function", s->function}, {"mod", s->mod}, {"input", s->input}});
    }
    if (!r.params.contains("worktree") || !r.params["worktree"].is_object()) return build(b);
    // 先新建 worktree。可能要很久，期间出现的终端与它无关
    Json p{{"folder", b->workspace.folder}, {"branch", text(r.params["worktree"], "branch")}};
    if (r.params.contains("machine")) p["machine"] = r.params["machine"];
    hub_.call(r.clientSerial(), "worktree.create", std::move(p), [this, b](const Json& made, const RequestError* e) {
        if (e) return b->request.fail(e->code, e->what());
        b->workspace.folder = text(made, "folder");
        b->workspace.used({text(b->request.params, "machine", std::string(kLocalMachine)), text(made, "path"), text(made, "project")});
        b->note = text(made, "note");
        build(b);
    });
}

void Workspaces::build(const std::shared_ptr<Building>& b) {
    ++starting_;  // 整个过程中出现的终端都可能属于它
    buildNext(b);
}

void Workspaces::buildNext(const std::shared_ptr<Building>& b) {
    while (!b->rest.empty()) {
        const Json entry = b->rest.front();
        b->rest.erase(b->rest.begin());
        Panel panel;
        try {
            panel = makePanel(entry);
        } catch (const RequestError&) {
            continue;  // layout 提到的 mod 没有安装
        }
        // 用户选择的程序在第一个终端里运行，其余的打开 shell
        Json p = sizeOf(b->request.params);
        p["cwd"] = b->workspace.folder;
        if (b->request.params.contains("machine")) p["machine"] = b->request.params["machine"];
        if (!b->started) {
            for (const char* k : {"command", "argv", "attach"})
                if (b->request.params.contains(k)) p[k] = b->request.params[k];
        }
        return prepare(b->request, std::move(panel), std::move(p), [this, b](Panel ready, const RequestError* e) {
            if (e && !b->started) {
                --starting_;
                const auto& made = b->workspace.worktrees;
                b->request.fail(e->code, made.empty() ? e->what() : say("{}。已经新建了 worktree：{}", e->what(), made[0].path));
                return adopt();
            }
            if (!e) {
                b->started |= !ready.term.empty();
                if (b->main) b->workspace.insertMain(std::move(ready));
                else b->workspace.insert(std::move(ready), {});
            }
            buildNext(b);
        });
    }
    finishBuilding(b);
}

void Workspaces::finishBuilding(const std::shared_ptr<Building>& b) {
    Workspace& w = b->workspace;
    // 准备其它面板时，先启动的程序可能已经结束
    for (std::size_t i = w.panels.size(); i-- > 0;)
        if (!w.panels[i].term.empty() && !terms_.contains(w.panels[i].term)) w.take(i);
    if (const auto it = std::ranges::find_if(w.panels, [](const Panel& p) { return !p.term.empty(); });
        it != w.panels.end())
        w.folder = text(terms_[it->term], "cwd", w.folder);
    if (!w.hasTerminal()) {
        w.folder = expandHome(w.folder);
        readGit(w);
    }
    add(w);
    Json d = w.describe();
    if (!b->note.empty()) d["note"] = b->note;
    b->request.ok(std::move(d));
    --starting_;
    adopt();
}

void Workspaces::startTerminal(std::uint64_t client, Json params,
                               std::function<void(const std::string&, const RequestError*)> done) {
    ++starting_;
    hub_.call(client, "term.create", std::move(params),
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
        if (!catalog_.choices().choose(kTerminal)) return;
        Workspace w;
        w.id = "w" + std::to_string(nextWorkspace_++);
        w.folder = text(info, "cwd");
        w.arrangement = catalog_.choices().arrangement();
        setBasis(w);
        Panel p = makePanel({{"function", kTerminal}});
        p.show(term);
        w.insert(std::move(p), {});
        add(std::move(w));
    }
}

// folder 在本机，并且不是来自终端
void Workspaces::readGit(Workspace& w) {
    w.git = files_.git(w.folder);
    w.reads = true;
}

void Workspaces::add(Workspace w) {
    workspaces_.push_back(std::move(w));
    publish(workspaces_.back());
    noteEntered(workspaces_.back());
}

// 记下其中的终端现在所在的 git worktree
void Workspaces::noteEntered(Workspace& w) {
    for (const Panel& p : w.panels)
        if (const auto info = terms_.find(p.term); info != terms_.end())
            noteWorktree(w, p.term, text(info->second, "repo"), text(info->second, "project"));
}

void Workspaces::noteWorktree(Workspace& w, const std::string& term, const std::string& path, const std::string& project) {
    const auto address = TermAddr::parse(term);
    if (!address || path.empty() || project.empty() || path == project) return;  // 主仓库不是
    const std::string machine = address->machine();
    if (!w.used({machine, path, project})) return;
    publish(w);
    // 子 agent 没有改动时，它的会自动删除，不能越积越多
    Json paths = Json::array();
    for (const Worktree& t : w.worktrees)
        if (t.machine == machine) paths.push_back(t.path);
    hub_.call(0, "worktree.missing", {{"machine", machine}, {"paths", paths}}, [this, id = w.id, machine](const Json& ok, const RequestError* e) {
        const auto it = std::ranges::find(workspaces_, id, &Workspace::id);
        if (e || it == workspaces_.end()) return;
        const auto gone = ok.at("missing").get<std::vector<std::string>>();
        if (std::erase_if(it->worktrees, [&](const Worktree& t) { return t.machine == machine && std::ranges::find(gone, t.path) != gone.end(); }))
            publish(*it);
    });
}

// ---- 面板 ----

Panel Workspaces::makePanel(const Json& what) {
    const std::string function = text(what, "function");
    const Mod& mod = catalog_.choose(function, text(what, "mod"));
    Panel p;
    p.id = "p" + std::to_string(nextPanel_++);
    // 直接打开终端 mod 时，与通过功能打开相同
    p.function = function.empty() && mod.canProvide(kTerminal) ? kTerminal : function;
    p.wanted = mod.id;
    p.confirms = catalog_.choices().confirms(p.function);
    setMod(p, mod);
    p.area = mod.area;
    if (what.contains("input") && what["input"].is_object()) p.input = what["input"];
    setCall(p, text(what, "call"), text(what, "caller"));
    return p;
}

void Workspaces::prepare(const Request& r, Panel panel, Json terminal,
                         std::function<void(Panel, const RequestError*)> done) {
    if (panel.function != kTerminal) return done(std::move(panel), nullptr);
    startTerminal(r.clientSerial(), std::move(terminal),
                  [panel = std::move(panel), done = std::move(done)](const std::string& term, const RequestError* e) mutable {
                      if (!e) panel.show(term);
                      done(std::move(panel), e);
                  });
}

void Workspaces::setCall(Panel& p, const std::string& call, const std::string& caller) const {
    p.call = call;
    p.caller = caller;
    const auto f = catalog_.data().functions.find(p.function);
    p.asks = call.empty() || f == catalog_.data().functions.end() ? "" : text(f->second, "title");
}

void Workspaces::setMod(Panel& p, const Mod& mod) const {
    p.mod = mod.id;
    p.switchable = catalog_.choices().switchable(p.function, mod);
}

void Workspaces::openPanel(const Request& r) {
    Panel panel = makePanel(r.params);
    const Mod& mod = *catalog_.data().mod(panel.mod);
    // 整个窗口共用的面板由窗口自己保存，没有编号
    if (mod.perWindow()) {
        panel.id.clear();
        Json d = panel.describe();
        d["scope"] = "window";
        return r.ok(std::move(d));
    }
    if (!mod.inWorkspace()) throw RequestError("bad_request", mod.hasInterface() ? say("{}不能单独打开", mod.title) : say("{}没有界面，不能打开", mod.title));
    Workspace& w = find(r.params);
    // 请用户确认的面板单独一个，不占用用户自己打开的，其中可能有写了一半的内容
    const auto same = std::ranges::find_if(w.panels, [&](const Panel& p) { return p.mod == mod.id && p.confirms == panel.confirms; });
    if (!mod.multiple && panel.function != kTerminal && same != w.panels.end()) {
        // 有人在等结果时，用户再次打开的是同一个面板，不能换成别的内容
        if (same->call.empty() || !panel.call.empty()) {
            same->input = panel.input;
            ++same->requests;
            same->function = panel.function;
            same->switchable = panel.switchable;
            setCall(*same, panel.call, panel.caller);
            publish(w);
        }
        return r.ok(w.describe(*same));
    }
    Json terminal = sizeOf(r.params);
    terminal["cwd"] = text(panel.input, "cwd", w.folder);
    if (const std::string command = text(panel.input, "command"); !command.empty()) terminal["command"] = command;
    // 与工作区中已有的终端在同一台机器上
    for (const Panel& other : w.panels)
        if (const auto a = TermAddr::parse(other.term)) terminal["machine"] = a->machine();
    prepare(r, std::move(panel), std::move(terminal),
            [this, r, id = w.id, room = roomFor(mod, r.params)](Panel ready, const RequestError* e) {
        if (e) return r.fail(e->code, e->what());
        const auto it = std::ranges::find(workspaces_, id, &Workspace::id);
        if (it == workspaces_.end())  // 期间被关闭，终端会得到自己的工作区
            return r.fail("unknown_workspace", say("工作区已关闭"));
        follow(*it);
        it->insert(std::move(ready), room);
        publish(*it);
        r.ok(it->describe(it->panels.back()));
        noteEntered(*it);
    });
}

// 用户把面板拖到别处。只是试一试时，应答说明放下后是什么样
void Workspaces::movePanel(const Request& r) {
    const std::string panel = text(r.params, "panel");
    Workspace& w = *findPanel(panel).first;
    follow(w);
    Arrangement next = w.arrangement;
    if (!next.move(panel, text(r.params, "to"), text(r.params, "edge"))) throw RequestError("bad_request", say("不能放到那里"));
    const Json tree = next.describe();
    if (!flag(r.params, "try")) {
        w.arrangement = std::move(next);
        adjusted(w);
    }
    r.ok({{"tree", tree}});
}

// 用户刚刚调整了 w。通常以后都照此摆放；不是按现在的 layout 摆放的，只影响它自己
void Workspaces::adjusted(Workspace& w) {
    w.adjusted = true;
    w.local = !w.main.empty() || w.layout.empty() || w.layout != catalog_.data().layoutId;
    publish(w);
    if (w.local) return;
    catalog_.adjust(w.arrangement);
    setBasis(w);
}

void Workspaces::setBasis(Workspace& w) const {
    w.layout = catalog_.data().layoutId;
    w.basis = catalog_.choices().basis();
}

// 按现在的 layout 和用户的调整，重新摆放已经打开的面板
Arrangement Workspaces::arranged(const Workspace& w, bool sizes) const {
    Arrangement next = catalog_.choices().arrangement();
    for (const Panel& p : w.panels) {
        if (p.id == w.main) next.placeMain(p.id, p.function, p.mod);
        else next.place(p.id, p.function, p.mod, p.area, {});
    }
    next.keep(w.arrangement, sizes);
    return next;
}

void Workspaces::arrangeAgain(Workspace& w) {
    w.arrangement = arranged(w, false);
    setBasis(w);
    w.adjusted = w.local = false;
    publish(w);
}

// 换了 layout，或者改了它的文件：已经打开的面板移到新的位置，不关闭，也不新开。
// 用户对每个 layout 的调整由 choices 记住，只影响一个工作区的不保留。只换图片时不移动
void Workspaces::rearrange() {
    if (catalog_.data().layoutId.empty()) return;  // 安全模式是暂时的
    const Json now = catalog_.choices().origin();
    const Arrangement next = catalog_.choices().arrangement();
    for (Workspace& w : workspaces_)
        if (w.basis.is_array() && w.basis[0] != now) arrangeAgain(w);
        else if (w.arrangement.takePictures(next, w.main)) publish(w);
}

// 在别的工作区调整过以后，这里以后打开的面板也照新的摆放。
// 已经打开的不能因此移动，做不到时仍用原来的
void Workspaces::follow(Workspace& w) {
    if (w.local || w.basis == catalog_.choices().basis()) return;
    Arrangement next = arranged(w, true);
    if (next.describe() != w.arrangement.describe()) return;
    w.arrangement = std::move(next);
    setBasis(w);
}

Arrangement::Room Workspaces::roomFor(const Mod& mod, const Json& params) {
    constexpr double kMargin = 12, kBar = 28;  // 终端四周的空白；标题栏的高度
    Arrangement::Room room;
    room.least = {mod.minWidth, mod.minHeight};
    const double scale = std::max(0.1, real(params, "scale", 1));  // cellWidth 和 cellHeight 是屏幕上的像素
    if (mod.minColumns > 0) room.least.width = mod.minColumns * num(params, "cellWidth", 8) / scale + kMargin;
    if (mod.minRows > 0) room.least.height = mod.minRows * num(params, "cellHeight", 20) / scale + kMargin;
    room.least.height += kBar;
    if (const auto it = params.find("sizes"); it != params.end() && it->is_object())
        for (const auto& [panel, size] : it->items())
            if (size.is_object()) room.panels[panel] = {real(size, "width", 0), real(size, "height", 0)};
    return room;
}

// 用户换用另一个 mod 显示面板。输入和等待它的调用不变
void Workspaces::usePanel(const Request& r) {
    const auto [w, i] = findPanel(text(r.params, "panel"));
    Panel& p = w->panels[i];
    if (p.function.empty()) throw RequestError("bad_request", say("这个面板不是通过功能打开的，不能换用别的 mod"));
    const Mod& mod = catalog_.choose(p.function, text(r.params, "mod"));
    if (!catalog_.choices().usable(mod.id)) throw RequestError("broken_mod", say("“{}”有错误，修好以后才能使用", mod.title));
    const auto same = [&](const Panel& x) { return x.mod == mod.id && x.confirms == p.confirms; };
    if (!mod.multiple && p.mod != mod.id && std::ranges::any_of(w->panels, same))
        throw RequestError("already_open", say("“{}”已经在这个工作区中打开，请先关闭它", mod.title));
    const bool moved = p.mod != mod.id;
    const std::string function = p.function, call = p.call, id = mod.id;
    p.wanted = id;
    setMod(p, mod);
    if (moved) publish(*w);
    // 以下可能打开或关闭别的面板，不能再使用 p
    if (moved && !call.empty() && callMoved_) callMoved_(call, id);
    hub_.call(0, "mod.used", {{"mod", id}, {"function", function}}, [](const Json&, const RequestError*) {});
    r.ok();
}

// 窗口不能用这个 mod 显示面板，换成别的
void Workspaces::panelFailed(const Request& r) {
    const std::string panel = text(r.params, "panel"), mod = text(r.params, "mod");
    const auto [w, i] = findPanel(panel);
    if (w->panels[i].mod == mod) {  // 可能已经换过了，例如另一个窗口也报告了
        hub_.call(0, "mod.failed",
                  {{"mod", mod}, {"revision", text(r.params, "revision")}, {"message", text(r.params, "message")}},
                  [](const Json&, const RequestError*) {});
        settle(text(r.params, "message"), panel);
    }
    r.ok();
}

// 使每个面板都由能用的 mod 显示：首先是打开时选中的，它打不开或已经卸载时换成别的，以后修好了再换回来
void Workspaces::settle(const std::string& reason, const std::string& failed) {
    const Choices& choices = catalog_.choices();
    std::vector<std::pair<std::string, std::string>> moved;  // 调用和它现在的 mod
    std::vector<std::string> stuck;                          // 没有 mod 可以显示、但有人在等结果的面板
    for (Workspace& w : workspaces_) {
        bool changed = false;
        for (Panel& p : w.panels) {
            const Mod* next = p.id == failed ? nullptr : catalog_.data().mod(p.mod);
            if (choices.usable(p.wanted))
                next = catalog_.data().mod(p.wanted);
            else if (!next)
                next = choices.instead(p.function, p.wanted);
            if (!next && !p.call.empty()) stuck.push_back(p.id);
            if (!next || next->id == p.mod) continue;
            setMod(p, *next);
            changed = true;
            if (!p.call.empty()) moved.emplace_back(p.call, p.mod);
        }
        if (changed) publish(w);
    }
    for (const auto& [call, mod] : moved)
        if (callMoved_) callMoved_(call, mod);
    for (const auto& id : stuck)
        hub_.call(0, "call.fail", {{"panel", id}, {"message", reason}}, [](const Json&, const RequestError*) {});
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
    const auto closing = termsOf(w);
    for (const Panel& p : w.panels) {
        if (!p.term.empty()) terms.push_back(p.term);
        if (!p.call.empty()) calls.push_back(p.call);
    }
    for (std::size_t i = w.panels.size(); i-- > 0;)
        if (w.panels[i].term.empty()) w.take(i);
    if (terms.empty()) {
        remove(w);
    } else {
        publish(w);
    }
    for (const auto& term : terms)
        hub_.call(0, "term.close", {{"term", term}}, [](const Json&, const RequestError*) {});
    dropCalls(calls);
    // 用户选择一起删除的 worktree。程序还在结束，由 worktree.remove 等待
    if (const Json remove = r.params.value("remove", Json::array()); remove.empty()) r.ok();
    else askMachines("worktree.remove", remove, closing, r);
}

// 它用过的、还在的 worktree。其中的终端即将关闭，不算正在使用
void Workspaces::listWorktrees(const Request& r) {
    const Workspace& w = find(r.params);
    askMachines("worktree.list", w.worktrees, termsOf(w), r);
}

// 其中的终端的编号，按机器分开
std::map<std::string, Json> Workspaces::termsOf(const Workspace& w) {
    std::map<std::string, Json> terms;
    for (const Panel& p : w.panels)
        if (const auto a = TermAddr::parse(p.term)) terms[a->machine()].push_back(a->id());
    return terms;
}

// 把 worktrees 交给各自所在的机器处理，得到的数组合在一起，note 依次相连。terms 是每台机器上即将关闭的终端
void Workspaces::askMachines(const std::string& method, const Json& worktrees, std::map<std::string, Json> terms, const Request& r) {
    struct Answer {
        std::size_t waiting = 0;
        Json all = {{"worktrees", Json::array()}, {"removed", Json::array()}, {"note", ""}};
    };
    std::map<std::string, Json> machines;
    for (const Json& t : worktrees)
        if (t.is_object()) machines[text(t, "machine", std::string(kLocalMachine))].push_back(t);
    const auto answer = std::make_shared<Answer>();
    if (machines.empty()) return r.ok(answer->all);
    answer->waiting = machines.size();
    for (auto& [machine, list] : machines) {
        Json p{{"machine", machine}, {"worktrees", std::move(list)}};
        if (terms.contains(machine)) p["terms"] = terms[machine];
        hub_.call(0, method, std::move(p), [r, answer, machine](const Json& ok, const RequestError* e) {
            std::string note = e ? e->what() : text(ok, "note");
            if (!e)
                for (const char* k : {"worktrees", "removed"})
                    for (Json one : ok.value(k, Json::array())) {
                        if (one.is_object()) one["machine"] = machine;
                        answer->all[k].push_back(std::move(one));
                    }
            std::string all = text(answer->all, "note");
            if (!note.empty()) answer->all["note"] = all.empty() ? note : say("{}；{}", all, note);
            if (--answer->waiting == 0) r.ok(answer->all);
        });
    }
}

// 在同一个面板里重新运行已结束的程序
void Workspaces::restart(const Request& r) {
    const std::string panel = text(r.params, "panel");
    const auto [w, i] = findPanel(panel);
    const std::string old = w->panels[i].term;
    const auto info = terms_.find(old);
    if (old.empty() || info == terms_.end() || !info->second.contains("exit"))
        throw RequestError("not_ended", say("程序还没有结束"));
    Json p = sizeOf(r.params);
    p["machine"] = TermAddr::parse(old)->machine();
    for (const char* k : {"command", "cwd", "name"}) p[k] = info->second[k];
    startTerminal(r.clientSerial(), std::move(p), [this, r, panel, old](const std::string& term, const RequestError* e) {
        if (e) return r.fail(e->code, e->what());
        try {
            const auto [w, i] = findPanel(panel);
            w->panels[i].show(term);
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
        const std::string term = text(e, "term");
        terms_[term] = e;
        for (Workspace& w : workspaces_)
            if (std::ranges::find(w.panels, term, &Panel::term) != w.panels.end())
                noteWorktree(w, term, text(e, "repo"), text(e, "project"));
        adopt();
    } else if (type == "term.worktree") {
        const std::string term = text(e, "term");
        for (Workspace& w : workspaces_)
            if (std::ranges::find(w.panels, term, &Panel::term) != w.panels.end())
                noteWorktree(w, term, text(e, "path"), text(e, "project"));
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
            w.reads = TermAddr::parse(term)->isLocal();
        }
        return removePanel(w, static_cast<std::size_t>(it - w.panels.begin()));
    }
}

// 最后一个面板关闭时，工作区随之关闭
void Workspaces::removePanel(Workspace& w, std::size_t index) {
    const std::string call = w.panels[index].call;
    w.take(index);
    if (!w.panels.empty()) {
        publish(w);
    } else {
        remove(w);
    }
    if (!call.empty()) dropCalls({call});
}

void Workspaces::remove(const Workspace& w) {
    hub_.broadcast({{"t", "workspace.closed"}, {"workspace", w.id}});
    workspaces_.remove_if([id = w.id](const Workspace& x) { return x.id == id; });
}

// 在工作区已经更新之后调用：收到通知的一方可能马上打开新的面板
void Workspaces::dropCalls(const std::vector<std::string>& calls) {
    for (const auto& c : calls)
        if (callDropped_) callDropped_(c);
}

// ---- 重启后恢复 ----

struct Workspaces::Restoring {
    std::list<Workspace> list;
    std::string current;
    std::function<void()> done;
    std::size_t left = 1;  // 还在启动的终端；全部发出之前先算一个
};

Json Workspaces::save() const {
    Json list = Json::array();
    for (const Workspace& w : workspaces_)
        if (Json one = w.save(terms_); !one.is_null()) list.push_back(std::move(one));
    return {{"workspaces", list}, {"current", current_}, {"nextWorkspace", nextWorkspace_}, {"nextPanel", nextPanel_}};
}

void Workspaces::restore(const Json& saved, std::function<void()> done) {
    auto all = std::make_shared<Restoring>();
    all->current = text(saved, "current");
    all->done = std::move(done);
    nextWorkspace_ = std::max(nextWorkspace_, saved.value("nextWorkspace", nextWorkspace_));
    nextPanel_ = std::max(nextPanel_, saved.value("nextPanel", nextPanel_));
    ++starting_;
    for (const Json& from : saved["workspaces"]) {
        Workspace w;
        std::vector<std::pair<std::string, Json>> terminals;
        try {
            w = Workspace::load(from, terminals);
        } catch (const std::exception&) {
            continue;  // 文件被改动过，其余的仍然恢复
        }
        for (Panel& p : w.panels)
            if (const Mod* mod = catalog_.data().mod(p.mod)) setMod(p, *mod);
        Workspace& added = all->list.emplace_back(std::move(w));
        for (auto& [panel, start] : terminals) {
            ++all->left;
            startTerminal(0, std::move(start), [this, all, &added, panel](const std::string& term, const RequestError* e) {
                if (!e) std::ranges::find(added.panels, panel, &Panel::id)->show(term);
                if (--all->left == 0) finishRestoring(all);
            });
        }
    }
    if (--all->left == 0) finishRestoring(all);
}

void Workspaces::finishRestoring(const std::shared_ptr<Restoring>& all) {
    for (Workspace& w : all->list) {
        // 没有启动成功的，以及已经结束的
        for (std::size_t i = w.panels.size(); i-- > 0;)
            if (w.panels[i].function == kTerminal && !terms_.contains(w.panels[i].term)) w.take(i);
        if (w.panels.empty()) continue;
        if (!w.hasTerminal()) readGit(w);
        add(std::move(w));
    }
    current_ = all->current;
    rearrange();  // 可能在停止期间换了 layout
    settle(say("显示它的 mod 已经卸载"));  // 可能在停止期间卸载
    --starting_;
    adopt();
    all->done();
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

std::string Workspaces::modOf(const std::string& panel) const {
    for (const Workspace& w : workspaces_)
        if (const auto p = std::ranges::find(w.panels, panel, &Panel::id); p != w.panels.end()) return p->mod;
    return {};
}

bool Workspaces::exists(const std::string& id) const {
    return std::ranges::find(workspaces_, id, &Workspace::id) != workspaces_.end();
}

bool Workspaces::release(const std::string& panel) {
    for (Workspace& w : workspaces_)
        for (Panel& p : w.panels)
            if (p.id == panel) {
                if (!p.call.empty()) {
                    setCall(p, "", "");
                    publish(w);
                }
                return !p.keeps;
            }
    return true;
}

// ---- 查找 ----

Workspace& Workspaces::find(const Json& p) {
    const auto it = std::ranges::find(workspaces_, text(p, "workspace"), &Workspace::id);
    if (it == workspaces_.end()) throw RequestError("unknown_workspace", say("没有工作区 {}", text(p, "workspace")));
    return *it;
}

std::pair<Workspace*, std::size_t> Workspaces::findPanel(const std::string& id) {
    for (Workspace& w : workspaces_)
        if (const auto it = std::ranges::find(w.panels, id, &Panel::id); it != w.panels.end())
            return {&w, static_cast<std::size_t>(it - w.panels.begin())};
    throw RequestError("unknown_panel", say("没有面板 {}", id));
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
