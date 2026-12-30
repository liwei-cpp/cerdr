#include "workspaces.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QGuiApplication>
#include <QJsonArray>
#include <QMultiHash>
#include <QSet>
#include <algorithm>
#include <functional>

#include "agents.h"
#include "callback.h"
#include "server_link.h"
#include "show_file.h"
#include "worktrees.h"

// ---- 面板 ----

PanelInfo::PanelInfo(const QJsonObject& info, WorkspaceInfo* workspace, QObject* parent, PanelInfo* target)
    : QObject(parent), workspace_(workspace), target_(target), id_(info["panel"].toString()) {
    keeps = info["keeps"].toBool();
    update(info);
}

// 用来显示的目录名
static QString folderLabel(const QString& path) {
    if (path == QDir::homePath()) return "~";
    const QString name = path.section('/', -1);
    return name.isEmpty() ? path : name;
}

QVariant PanelInfo::pick(const QVariantList& from) const {
    // 编号写作 p12，由后台保存，重启以后不变。整个窗口共用的面板没有编号
    const qsizetype number = QStringView(id_).mid(1).toLongLong();
    return from.isEmpty() ? QVariant() : from[number % from.size()];
}

void PanelInfo::update(const QJsonObject& i) {
    const QString function = i["function"].toString(), mod = i["mod"].toString();
    const QVariantMap input = i["input"].toObject().toVariantMap();
    const bool other = function != function_ || i["switchable"].toBool() != switchable_;
    function_ = function;
    switchable_ = i["switchable"].toBool();
    confirms_ = i["confirms"].toBool();
    if (mod != mod_)
        setMod(mod, i["state"].toVariant());
    else if (other)
        emit modChanged();
    if (const bool titled = i["titled"].toBool(); titled != titled_) {
        titled_ = titled;
        emit titledChanged();
    }
    if (input != input_) {
        input_ = input;
        emit inputChanged();
    }
    if (const QString asks = i["asks"].toString(); asks != asks_) {
        asks_ = asks;
        emit asksChanged();
    }
    if (const QString call = i["call"].toString(); call != call_) {
        call_ = call;
        caller_ = i["caller"].toString();
        asked_.start();
        if (!call.isEmpty()) reveal();  // 有新的请求等用户处理，不能被挡住
        emit callChanged();
    }
    // 最后通知，这时其余的已经是新的
    if (const int requests = i["requests"].toInt(); requests != requests_) {
        requests_ = requests;
        emit requestsChanged();
    }
}

void PanelInfo::setMod(const QString& mod, const QVariant& saved) {
    if (mod == mod_) return;
    mod_ = mod;
    state = saved;
    emit modChanged();
}

void PanelInfo::setMaximized(bool on) {
    if (on == maximized_ || !workspace_) return;
    if (on)
        for (QObject* p : workspace_->panels()->items()) static_cast<PanelInfo*>(p)->setMaximized(false);
    maximized_ = on;
    emit maximizedChanged();
    workspace_->updateHidden();
}

void PanelInfo::setActive(bool on) {
    if (on == active_) return;
    active_ = on;
    emit activeChanged();
}

// ---- 面板的状态 ----

void PanelInfo::changed() {
    if (workspace_) emit reported();  // 工作区的状态也要重新计算
    else refresh();
}

void PanelInfo::setReport(const QVariantMap& status) {
    Status next = Status::reported(status);
    if (next.state == "done" && seen_) next = Status::of("idle", {});  // 用户正看着，不用再提醒
    if (next == report_) return;
    report_ = next;
    changed();
}

void PanelInfo::setUnusable(const QString& reason) {
    if (reason == unusable_) return;
    unusable_ = reason;
    changed();
}

void PanelInfo::setSeen(bool on) {
    if (on == seen_) return;
    seen_ = on;
    if (on && report_.state == "done") setReport({{"state", "idle"}});
}

// 依次取：不能用，有人在等结果，mod 报告的。显示终端的 mod 也一样，见 Panel::status
void PanelInfo::refresh() {
    Status next = report_;
    if (!unusable_.isEmpty()) next = Status::of("unusable", unusable_);
    else if (!asks_.isEmpty()) next = Status::of("blocked", tr("请你%1").arg(asks_));
    const QString reason = next.state + '\n' + asks_;
    if (next.since == 0) next.since = reason == reason_ ? status_.since : double(QDateTime::currentMSecsSinceEpoch());
    reason_ = reason;
    if (next == status_) return;
    status_ = next;
    emit statusChanged();
}

void PanelInfo::bringToFront() {
    static int last = 0;
    front_ = ++last;
}

void PanelInfo::reveal() {
    if (!hidden_) return;
    bringToFront();
    // 同一组标签页中有一个放大了，换成放大这一个；其它面板放大时还原
    const bool large = std::ranges::any_of(tabs_, &PanelInfo::maximized);
    for (QObject* p : workspace_->panels()->items()) static_cast<PanelInfo*>(p)->setMaximized(false);
    if (large) setMaximized(true);
    workspace_->updateHidden();
}

void PanelInfo::close() {
    if (workspace_) emit workspace_->all()->panelCloseRequested(this);
}

void PanelInfo::use(const QString& mod) {
    if (workspace_) emit workspace_->all()->modSwitchRequested(this, mod);
}

void PanelInfo::show() {
    if (!workspace_) return;
    reveal();
    emit workspace_->all()->panelWanted(this);
}

void PanelInfo::copyFile() { QGuiApplication::clipboard()->setText(file_); }

void PanelInfo::showFile() {
    const QString machine = workspace_ ? workspace_->machine() : QString();
    if (machine.isEmpty() || machine == "local") return ::showFile(file_);
    emit workspace_->all()->failed(tr("这个文件在别的机器上"));
}

// ---- 工作区 ----

WorkspaceInfo::WorkspaceInfo(QString id, Workspaces* all) : QObject(all), all_(all), id_(std::move(id)) {}

void WorkspaceInfo::select() { all_->goTo(this); }

void WorkspaceInfo::close() { emit all_->closeRequested(this); }

void WorkspaceInfo::rename(const QString& name) { all_->request("workspace.rename", {{"workspace", id_}, {"name", name}}); }

PanelInfo* WorkspaceInfo::panel(const QString& id) const {
    for (QObject* p : panels_.items())
        if (static_cast<PanelInfo*>(p)->id() == id) return static_cast<PanelInfo*>(p);
    return nullptr;
}

// 哪些面板排成标签页，写在切分树中
void WorkspaceInfo::updateTabs() {
    QHash<PanelInfo*, QList<PanelInfo*>> groups;
    const std::function<void(const QJsonObject&)> visit = [&](const QJsonObject& node) {
        for (const char* key : {"row", "column"})
            for (const auto& child : node[key].toArray()) visit(child.toObject());
        QList<PanelInfo*> group;
        for (const auto& id : node["tabs"].toArray())
            if (PanelInfo* p = panel(id.toString())) group.append(p);
        for (PanelInfo* p : std::as_const(group)) groups[p] = group;
    };
    visit(tree_);
    for (QObject* o : panels_.items()) {
        auto* p = static_cast<PanelInfo*>(o);
        if (const QList<PanelInfo*> group = groups.value(p); group != p->tabs_) {
            p->tabs_ = group;
            emit p->tabsChanged();
        }
    }
    updateHidden();
}

void WorkspaceInfo::updateHidden() {
    const auto& all = panels_.items();
    const bool large = std::ranges::any_of(all, [](QObject* p) { return static_cast<PanelInfo*>(p)->maximized_; });
    for (QObject* o : all) {
        auto* p = static_cast<PanelInfo*>(o);
        const bool behind = std::ranges::any_of(p->tabs_, [p](const PanelInfo* x) { return x->front_ > p->front_; });
        const bool hidden = large ? !p->maximized_ : behind;
        if (hidden == p->hidden_) continue;
        p->hidden_ = hidden;
        emit p->hiddenChanged();
    }
}

PanelInfo* WorkspaceInfo::urgentPanel() const {
    PanelInfo* found = nullptr;
    for (QObject* o : panels_.items())
        if (auto* p = static_cast<PanelInfo*>(o); p->urgency() > (found ? found->urgency() : 0)) found = p;
    return found;
}

void WorkspaceInfo::update(const QJsonObject& i) {
    lastFolder_ = i["folder"].toString();
    lastProject_ = i["project"].toString();
    lastRepo_ = i["repo"].toString();
    usedWorktrees_ = !i["worktrees"].toArray().isEmpty();
    if (const QString name = i["name"].toString(); name != name_) {
        name_ = name;
        emit nameChanged();
    }
    // 在增加面板之前，这样新的面板一出现就有位置
    if (const QJsonObject tree = i["tree"].toObject(); tree != tree_) {
        tree_ = tree;
        emit treeChanged();
    }
    if (const bool adjusted = i["adjusted"].toBool(); adjusted != adjusted_) {
        adjusted_ = adjusted;
        emit adjustedChanged();
    }
    QList<QObject*> gone = panels_.items();
    QList<PanelInfo*> added;
    for (const auto& v : i["panels"].toArray()) {
        const QJsonObject o = v.toObject();
        const auto it = std::ranges::find_if(panels_.items(), [&](QObject* p) {
            return static_cast<PanelInfo*>(p)->id() == o["panel"].toString();
        });
        if (it != panels_.items().end()) {
            gone.removeOne(*it);
            static_cast<PanelInfo*>(*it)->update(o);
        } else {
            auto* p = new PanelInfo(o, this, this);
            connect(p, &PanelInfo::titleChanged, this, &WorkspaceInfo::reported);  // 可能用作工作区的名字
            connect(p, &PanelInfo::reported, this, &WorkspaceInfo::reported);
            p->bringToFront();
            panels_.append(p);
            added.append(p);
        }
    }
    for (QObject* p : gone) {
        panels_.take(p);
        p->deleteLater();
    }
    updateTabs();
    for (PanelInfo* p : std::as_const(added)) p->reveal();
    QStringList mods;
    for (QObject* o : panels_.items())
        if (const auto* p = static_cast<PanelInfo*>(o); !p->confirms()) mods.append(p->mod());
    if (mods != openMods_) {
        openMods_ = mods;
        emit openModsChanged();
    }
    QString asks;
    for (QObject* p : panels_.items())
        if (asks.isEmpty()) asks = static_cast<PanelInfo*>(p)->asks();
    if (asks != asks_) {
        asks_ = asks;
        emit asksChanged();
    }
}

void WorkspaceInfo::refresh(const Terminals& all) {
    QList<TerminalInfo*> terminals;
    const PanelInfo* shown = nullptr;
    // 同样紧急时，先说明 agent 请用户做的事
    const auto weight = [](const PanelInfo* p) { return std::pair(p->status_.weight(), !p->asks_.isEmpty()); };
    for (QObject* o : panels_.items()) {
        auto* p = static_cast<PanelInfo*>(o);
        TerminalInfo* t = all.find(p->input()["term"].toString());
        if (t) terminals.append(t);
        p->terminal_ = t;
        p->refresh();
        if (!shown || weight(p) > weight(shown)) shown = p;
    }
    TerminalInfo* urgent = nullptr;
    for (TerminalInfo* t : std::as_const(terminals))
        if (!urgent || t->urgency() > urgent->urgency()) urgent = t;
    TerminalInfo* first = terminals.value(0);
    const auto set = [this](QString& field, const QString& value, void (WorkspaceInfo::*changed)()) {
        if (field == value) return;
        field = value;
        emit(this->*changed)();
    };
    if (terminals != terminals_) {
        terminals_ = terminals;
        emit terminalsChanged();
    }
    if (urgent != terminal_) {
        terminal_ = urgent;
        emit terminalChanged();
    }
    if (const Status next = shown ? shown->status_ : Status(); next != status_) {
        const bool other = next.urgency != status_.urgency;
        status_ = next;
        emit statusChanged();
        if (other) emit urgencyChanged();
    }
    set(folder_, first ? first->cwd() : lastFolder_, &WorkspaceInfo::folderChanged);
    set(branch_, first ? first->branch() : QString(), &WorkspaceInfo::branchChanged);
    const QString project = first ? first->project() : lastProject_.isEmpty() ? folder_ : lastProject_;
    const QString machine = first ? first->address().section('/', 0, 0) : QStringLiteral("local");
    if (project != project_ || machine != machine_) {
        project_ = project;
        machine_ = machine;
        emit projectChanged();
    }
    QList<AgentInfo*> agents;
    for (QObject* o : panels_.items()) {
        auto* p = static_cast<PanelInfo*>(o);
        if (!AgentInfo::is(p)) continue;
        const auto it = std::ranges::find(agents_, p, &AgentInfo::panel);
        agents.append(it != agents_.end() ? *it : new AgentInfo(p));
        agents.last()->refresh();
    }
    if (agents == agents_) return;
    const QList<AgentInfo*> gone = std::exchange(agents_, agents);
    emit agentsChanged();
    for (AgentInfo* a : gone)
        if (!agents_.contains(a)) a->deleteLater();
}

QString WorkspaceInfo::ownLabel() const {
    if (!name_.isEmpty()) return name_;
    if (!branch_.isEmpty()) return branch_;
    const auto* panel = panels_.count() ? static_cast<PanelInfo*>(panels_.items().constFirst()) : nullptr;
    if (terminals_.isEmpty() && panel && !panel->title().isEmpty()) return panel->title();
    return folderLabel(folder_);
}

QString WorkspaceInfo::fullLabel() const {
    return name_.isEmpty() && branch_.isEmpty() ? label_ : projectLabel_ + " · " + label_;
}

void WorkspaceInfo::setLabels(const QString& label, const QString& project) {
    if (label == label_ && project == projectLabel_) return;
    label_ = label;
    projectLabel_ = project;
    emit labelChanged();
}

// ---- 全部工作区 ----

Workspaces::Workspaces(ServerLink* link, Terminals* terminals, QObject* parent)
    : ObjectList("workspace", parent), link_(link), terminals_(terminals) {
    connect(link, &ServerLink::message, this, &Workspaces::received);
    connect(terminals, &Terminals::changed, this, &Workspaces::refresh);
    connect(link, &ServerLink::readyChanged, this, [this] {
        if (link_->ready() || !ready_) return;
        ready_ = false;
        emit readyChanged();
    });
}

void Workspaces::load() {
    link_->request("workspace.list", {}, [this](const QJsonObject& ok, const QString& error) {
        if (!error.isEmpty()) return emit failed(error);
        QList<QObject*> gone = items();
        for (const auto& w : ok["workspaces"].toArray()) gone.removeOne(put(w.toObject()));
        for (QObject* w : gone) drop(static_cast<WorkspaceInfo*>(w));
        if (!current_) {
            WorkspaceInfo* last = find(ok["current"].toString());
            setCurrent(last ? last : static_cast<WorkspaceInfo*>(items().value(count() - 1)));
        }
        ready_ = true;
        emit readyChanged();
    });
}

void Workspaces::received(const QJsonObject& m) {
    const QString type = m["t"].toString();
    if (type == "workspace.info")
        put(m);
    else if (type == "workspace.closed")
        drop(find(m["workspace"].toString()));
}

WorkspaceInfo* Workspaces::find(const QString& id) const {
    for (QObject* w : items())
        if (static_cast<WorkspaceInfo*>(w)->id() == id) return static_cast<WorkspaceInfo*>(w);
    return nullptr;
}

WorkspaceInfo* Workspaces::put(const QJsonObject& info) {
    const QString id = info["workspace"].toString();
    WorkspaceInfo* w = find(id);
    const bool isNew = !w;
    if (isNew) {
        w = new WorkspaceInfo(id, this);
        connect(w, &WorkspaceInfo::reported, this, [this, w] {
            w->refresh(*terminals_);
            arrange();
        });
    }
    w->update(info);
    w->refresh(*terminals_);
    if (isNew) append(w);
    arrange();
    return w;
}

void Workspaces::drop(WorkspaceInfo* w) {
    if (!w) return;
    if (w == current_) {
        const qsizetype i = order_.indexOf(w);
        setCurrent(i + 1 < order_.size() ? order_[i + 1] : i > 0 ? order_[i - 1] : nullptr);
    }
    take(w);
    arrange();
    w->deleteLater();
}

void Workspaces::refresh() {
    for (QObject* w : items()) static_cast<WorkspaceInfo*>(w)->refresh(*terminals_);
    arrange();
}

void Workspaces::arrange() {
    nameAll();
    QList<WorkspaceInfo*> order, waiting;
    QStringList projects;
    const auto projectOf = [](const WorkspaceInfo* w) { return QString(w->machine() + w->project()); };
    for (QObject* o : items()) {
        auto* w = static_cast<WorkspaceInfo*>(o);
        order.append(w);
        if (w->urgency() > 0) waiting.append(w);
        if (!projects.contains(projectOf(w))) projects.append(projectOf(w));
    }
    std::ranges::stable_sort(order, {}, [&](const WorkspaceInfo* w) { return projects.indexOf(projectOf(w)); });
    std::ranges::stable_sort(waiting, {}, [](const WorkspaceInfo* w) { return std::pair(-w->urgency(), w->since()); });
    if (order != order_ || waiting != waiting_) {
        order_ = order;
        waiting_ = waiting;
        emit orderChanged();
    }
    emit arranged();
}

// 规则见 docs/workspaces.md“工作区”中的“名字”
void Workspaces::nameAll() {
    QMultiHash<QString, QString> projects;  // 目录名 → 全部同名的项目
    QSet<std::pair<QString, QString>> used;  // 项目和其中已经用过的名字
    const auto key = [](const WorkspaceInfo* w, const QString& label) { return std::pair(w->machine() + w->project(), label); };
    for (QObject* o : items()) {
        const auto* w = static_cast<WorkspaceInfo*>(o);
        if (!projects.contains(folderLabel(w->project()), w->project())) projects.insert(folderLabel(w->project()), w->project());
        if (!w->name().isEmpty()) used.insert(key(w, w->name()));
    }
    for (QObject* o : items()) {
        auto* w = static_cast<WorkspaceInfo*>(o);
        QString project = folderLabel(w->project()), label = w->ownLabel();
        if (projects.count(project) > 1)
            if (const QString above = w->project().section('/', -2, -2); !above.isEmpty()) project = above + '/' + project;
        for (int n = 2; w->name().isEmpty() && used.contains(key(w, label)); ++n) label = w->ownLabel() + ' ' + QString::number(n);
        used.insert(key(w, label));
        w->setLabels(label, project);
    }
}

// ---- 操作 ----

void Workspaces::setCurrent(WorkspaceInfo* w) {
    if (current_ == w) return;
    current_ = w;
    if (w && link_->ready()) link_->request("workspace.select", {{"workspace", w->id()}}, nullptr);
    emit currentChanged();
}

// 有需要用户处理的面板时直接转到它，它可能在标签页的后面
void Workspaces::goTo(WorkspaceInfo* w, PanelInfo* p) {
    setCurrent(w);
    if (!p) p = w->urgentPanel();
    if (p) emit panelWanted(p);
}

void Workspaces::selectNext(int step) {
    const qsizetype n = order_.size();
    if (n > 0) setCurrent(order_[(order_.indexOf(current_) + step + n) % n]);
}

void Workspaces::selectWaiting() {
    if (!waiting_.isEmpty()) goTo(waiting_[(waiting_.indexOf(current_) + 1) % waiting_.size()]);
}

void Workspaces::create(const QVariantMap& what, const QJSValue& done) {
    QVariantMap p = terminals_->newSize();
    p.insert(what);
    link_->request("workspace.create", QJsonObject::fromVariantMap(p),
                   [this, done](const QJsonObject& ok, const QString& error) {
                       // 先通知调用者：切换工作区时，它所在的面板可能会关闭
                       // 等待期间用户可能已经关掉了它，这时由窗口提示
                       const bool told = giveResult(this, done, ok, error, false);
                       const QString note = error.isEmpty() ? ok["note"].toString() : told ? QString() : error;
                       if (!note.isEmpty()) emit failed(note);
                       if (error.isEmpty()) setCurrent(put(ok));
                   });
}

void Workspaces::closeNow(WorkspaceInfo* w, const QVariantList& remove) {
    if (!w) return;
    link_->request("workspace.close", {{"workspace", w->id()}, {"remove", Worktrees::toRemove(remove)}},
                   [this](const QJsonObject& ok, const QString& error) {
                       if (const QString note = error.isEmpty() ? ok["note"].toString() : error; !note.isEmpty()) emit failed(note);
                   });
}

void Workspaces::worktreesOf(WorkspaceInfo* w, std::function<void(QJsonArray)> done) {
    if (!w->usedWorktrees()) return done({});
    // 不能查看时照常关闭，它们都留着
    link_->request("workspace.worktrees", {{"workspace", w->id()}},
                   [done = std::move(done)](const QJsonObject& ok, const QString&) { done(ok["worktrees"].toArray()); });
}

void Workspaces::closePanel(PanelInfo* p) { request("panel.close", {{"panel", p->id()}}); }

void Workspaces::usePanel(PanelInfo* p, const QString& mod) {
    request("panel.use", {{"panel", p->id()}, {"mod", mod}});
}

void Workspaces::savePanel(PanelInfo* p, const QString& mod, const QVariant& state) {
    // 面板可能刚刚关闭，这时已经不需要保存，因此忽略错误
    link_->request("panel.save", {{"panel", p->id()}, {"mod", mod}, {"state", QJsonValue::fromVariant(state)}}, nullptr);
}

void Workspaces::restart(PanelInfo* p) {
    QJsonObject params = QJsonObject::fromVariantMap(terminals_->newSize());
    params["panel"] = p->id();
    request("panel.restart", params);
}

void Workspaces::resize(WorkspaceInfo* w, const QJsonArray& path, const QJsonArray& sizes, std::function<void()> done) {
    // 布局刚好变化时不调整，不必提示
    QJsonObject params{{"path", path}, {"sizes", sizes}};
    if (w) params["workspace"] = w->id();
    link_->request(w ? "workspace.resize" : "layout.resize", params,
                   [done = std::move(done)](const QJsonObject&, const QString&) { done(); });
}

void Workspaces::restoreLayout() {
    request("layout.restore", {{"workspace", current_ ? current_->id() : QString()}});
}

void Workspaces::saveLayout(const QString& name, std::function<void(QString)> done) {
    link_->request("layout.save", {{"name", name}},
                   [done = std::move(done)](const QJsonObject&, const QString& error) { done(error); });
}

void Workspaces::move(PanelInfo* p, const QString& to, const QString& edge) {
    request("panel.move", {{"panel", p->id()}, {"to", to}, {"edge", edge}});
}

void Workspaces::tryMove(PanelInfo* p, const QString& to, const QString& edge, std::function<void(QJsonObject)> done) {
    link_->request("panel.move", {{"panel", p->id()}, {"to", to}, {"edge", edge}, {"try", true}},
                   [done = std::move(done)](const QJsonObject& ok, const QString&) { done(ok["tree"].toObject()); });
}

void Workspaces::request(const QString& method, const QJsonObject& params) {
    link_->request(method, params, [this](const QJsonObject&, const QString& error) {
        if (!error.isEmpty()) emit failed(error);
    });
}
