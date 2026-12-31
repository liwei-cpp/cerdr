#include "panel_host.h"

#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickWindow>

#include "look.h"
#include "plugins.h"

namespace {
constexpr int kAgainMs = 60000;     // 这么久以内再次没有响应，就不再使用这个 mod
constexpr int kUnusableMs = 200;    // 等后台换成别的 mod 的时间
}

PanelHost::~PanelHost() {
    discard();
}

// 先使上下文失效，删除过程中其中的属性绑定就不会再计算，mod 不需要为此处理空值
void PanelHost::discard() {
    if (!panel_) return;
    {
        const Watchdog::Turn turn(panel_);
        emit panel_->leaving();
    }
    if (saveDelay_.isActive()) save();
    panel_->disconnect(this);
    panel_->setVisible(false);
    delete context_;
    panel_->deleteLater();
    panel_ = nullptr;
}

void PanelHost::setInfo(PanelInfo* i) {
    if (info_ == i) return;
    info_ = i;
    emit infoChanged();
}

void PanelHost::componentComplete() {
    QQuickItem::componentComplete();
    api_ = CerdrApi::of(this);
    saveDelay_.setSingleShot(true);
    saveDelay_.setInterval(300);
    connect(&saveDelay_, &QTimer::timeout, this, &PanelHost::save);
    connect(api_->catalog(), &Catalog::changed, this, &PanelHost::choose);
    unusableDelay_.setSingleShot(true);
    unusableDelay_.setInterval(kUnusableMs);
    connect(&unusableDelay_, &QTimer::timeout, this, [this] {
        if (info_ && !panel_) info_->setUnusable(problem_);
    });
    connect(this, &PanelHost::panelChanged, this, &PanelHost::tell);
    connect(this, &PanelHost::problemChanged, this, &PanelHost::tell);
    updateSeen();
    if (!info_) return;
    connect(info_, &PanelInfo::modChanged, this, &PanelHost::choose);
    connect(info_, &PanelInfo::inputChanged, this, [this] {
        const Watchdog::Turn turn(panel_);
        if (panel_) panel_->setInput(info_->input());
    });
    connect(info_, &PanelInfo::callChanged, this, [this] {
        const Watchdog::Turn turn(panel_);
        if (panel_) panel_->setCall(info_->call());
    });
    connect(info_, &PanelInfo::requestsChanged, this, [this] {
        const Watchdog::Turn turn(panel_);
        if (!panel_) return;
        panel_->setFunction(info_->function());
        panel_->setRequests(info_->requests());
    });
    // 被中断的代码可能还没有完全退出，稍后再处理
    connect(api_->watchdog(), &Watchdog::stopped, this, &PanelHost::stopped, Qt::QueuedConnection);
    choose();
}

void PanelHost::geometryChange(const QRectF& now, const QRectF& before) {
    QQuickItem::geometryChange(now, before);
    if (panel_ && !covering_.isValid()) panel_->setSize(now.size());
}

void PanelHost::takeFocus() {
    QQuickItem* target = this;
    if (panel_) target = panel_->focusItem() ? panel_->focusItem() : panel_.data();
    else if (substitute_ && substitute_->isVisible()) target = substitute_;
    target->forceActiveFocus();
}

void PanelHost::choose() {
    // 面板关闭以后，到真正删除之前，仍然会收到通知，这时已经不能加载 mod
    if (!info_ || !qmlEngine(this)) return;
    const ModInfo* mod = api_->catalog()->mod(info_->mod());
    if (!mod) {  // 已经卸载，也没有别的可以代替
        discard();
        mod_.clear();
        setProblem(info_->mod().isEmpty() ? tr("没有可以显示这里的 mod") : tr("没有安装 %1").arg(info_->mod()));
        return emit panelChanged();
    }
    if (panel_ && mod->id == mod_ && mod->revision == revision_) {
        const Watchdog::Turn turn(panel_);
        return panel_->setOptions(mod->options);
    }
    if (info_->title().isEmpty()) info_->setTitle(mod->title);  // 打不开时标题栏上也有名字
    const QString version = mod->id + '@' + mod->revision;
    if (version == failed_) {
        // 后台记下以后又忘掉，是用户要求再试一次
        recorded_ |= !mod->problem.isEmpty();
        if (!recorded_ || !mod->problem.isEmpty()) return;
    }
    recorded_ = !mod->problem.isEmpty();
    if (!mod->problem.isEmpty()) {  // 例如上次打开时使窗口崩溃，因此不能再试
        if (panel_ && mod_ == mod->id) return;  // 仍在显示上一个版本
        failed_ = version;
        discard();
        mod_.clear();
        setProblem(mod->problem);
        emit panelChanged();
        return report(*mod, problem_);  // 可能有 agent 在等结果
    }
    const QString error = load(*mod);
    failed_ = error.isEmpty() ? QString() : version;
    setProblem(error.isEmpty() ? QString() : tr("“%1”有错误：%2").arg(mod->title, error));
    if (!error.isEmpty()) report(*mod, problem_);
}

void PanelHost::tell() {
    if (!info_) return;
    info_->setReport(panel_ ? panel_->status() : QVariantMap());
    if (panel_ || problem_.isEmpty()) {
        unusableDelay_.stop();
        info_->setUnusable({});
    } else if (!unusableDelay_.isActive()) {
        unusableDelay_.start();
    }
}

void PanelHost::updateSeen() {
    if (info_) info_->setSeen(isVisible() && window() && window()->isActive());
}

void PanelHost::itemChange(ItemChange change, const ItemChangeData& data) {
    QQuickItem::itemChange(change, data);
    if (change == ItemSceneChange) {
        disconnect(watching_);
        if (data.window) watching_ = connect(data.window, &QWindow::activeChanged, this, &PanelHost::updateSeen);
    }
    if (change == ItemSceneChange || change == ItemVisibleHasChanged) updateSeen();
}

void PanelHost::cover(const QSizeF& size) {
    covering_ = size;
    setEnabled(false);
    setClip(true);
    if (panel_) panel_->setSize(size);
}

// 只是为了不接收鼠标才设为裁剪，不能真的裁掉。超出面板的部分由 mod 的根元素裁剪
QRectF PanelHost::clipRect() const {
    return covering_.isValid() ? QRectF(-1e5, -1e5, 2e5, 2e5) : QQuickItem::clipRect();
}

bool PanelHost::retryable() const {
    return info_ && api_ && api_->catalog()->mod(info_->mod());
}

void PanelHost::retry() {
    if (panel_ || !retryable()) return;
    const QString before = problem_;
    setProblem({});  // 再次出错时重新出现，用户由此知道试过了
    api_->link()->request("mod.retry", {{"mod", info_->mod()}}, [self = QPointer(this), before](const QJsonObject&, const QString& error) {
        if (!self || error.isEmpty()) return;
        self->setProblem(before);
        emit self->failed(error);
    });
}

void PanelHost::setProblem(const QString& p) {
    if (p == problem_) return;
    problem_ = p;
    emit problemChanged();
}

// 由后台决定换成哪个 mod。仍在显示它的上一个版本时不必换，只记下原因
void PanelHost::report(const ModInfo& mod, const QString& message) {
    const bool kept = panel_ && mod_ == mod.id, inWorkspace = !info_->id().isEmpty();
    QJsonObject p{{"mod", mod.id}, {"revision", mod.revision}, {"message", message}, {"function", info_->function()}};
    if (kept) p["kept"] = true;
    if (inWorkspace && !kept) {
        p["panel"] = info_->id();
        return api_->link()->request("panel.failed", p, nullptr);
    }
    // 整个窗口共用的面板和标题栏由窗口自己保存，因此自己换
    api_->link()->request("mod.failed", p, [info = info_](const QJsonObject& ok, const QString&) {
        if (const QString other = ok["mod"].toString(); info && !other.isEmpty()) info->setMod(other);
    });
}

void PanelHost::stopped(const QString& culprit) {
    const ModInfo* mod = api_->catalog()->mod(mod_);
    if (!panel_ || !mod || mod->revision != revision_) return;
    if (culprit.isEmpty() && mod->bundled) {
        // 它的绑定可能正好在中断时计算，没有得到结果。整个窗口共用的面板和标题栏没有自己的内容，重新加载
        if (info_->id().isEmpty() && !panel_->dirty()) load(*mod);
        return;
    }
    // 不知道是谁时，每个不是自带的都算，这样最多两次以后窗口总能恢复正常
    if (!culprit.isEmpty() && culprit != mod_) return;
    const bool again = lastStop_.isValid() && lastStop_.elapsed() < kAgainMs;
    lastStop_.start();
    if (again) retire(tr("“%1”一再没有响应，已经停用。修改它的文件后会重新加载").arg(mod->title));
    else if (!culprit.isEmpty()) emit api_->notified(tr("“%1”一直没有响应，已经中断它正在做的事").arg(mod->title));
}

void PanelHost::retire(const QString& message) {
    const ModInfo mod = *api_->catalog()->mod(mod_);
    const bool focused = panel_->hasActiveFocus();
    recorded_ = false;
    failed_ = mod.id + '@' + mod.revision;
    discard();
    mod_.clear();
    revision_.clear();
    setProblem(message);
    emit panelChanged();
    if (focused) takeFocus();
    report(mod, message);
}

bool PanelHost::answer(const QString& method, const QString& key, const QJsonValue& value) {
    if (!info_ || info_->call().isEmpty()) return false;
    api_->link()->request(method, {{"panel", info_->id()}, {key, value}},
                          [self = QPointer(this)](const QJsonObject&, const QString& error) {
                              if (self && !error.isEmpty()) emit self->failed(error);
                          });
    return true;
}

QString PanelHost::load(const ModInfo& mod) {
    Watchdog::Turn turn(this);
    // 窗口在这期间崩溃时，后台由此知道是谁引起的
    ServerLink* link = mod.bundled ? nullptr : api_->link();
    if (link) link->request("mod.loading", {{"mod", mod.id}}, nullptr);
    const auto loaded = qScopeGuard([link, id = mod.id] {
        if (link) link->request("mod.loaded", {{"mod", id}}, nullptr);
    });
    QQmlEngine* engine = qmlEngine(this);
    if (const QString error = plugins::prepare(engine, mod); !error.isEmpty()) return error;
    QQmlComponent component(engine, mod.main);
    const auto problem = [&component, &mod] {
        if (!component.isError()) return tr("%1 的根元素必须是 Panel").arg(component.url().fileName());
        const QQmlError e = component.errors().constLast();  // 前面的只说明它使用的哪个文件不能用，最后才是原因
        return plugins::explain(mod, QStringLiteral("%1 第 %2 行：%3").arg(e.url().fileName()).arg(e.line()).arg(e.description()));
    };
    if (component.isError()) return problem();
    auto* context = new QQmlContext(engine->rootContext());
    context->setProperty(Look::kMod, mod.id);
    QObject* object = component.beginCreate(context);
    auto* panel = qobject_cast<Panel*>(object);
    if (panel) {
        context->setParent(this);
        QQmlEngine::setObjectOwnership(panel, QQmlEngine::CppOwnership);
        panel->setParent(this);
        // 这时各个绑定还没有计算。不发出信号，这样 onInputChanged 只在以后真正变化时执行
        const QSignalBlocker quiet(panel);
        panel->mod = mod.id;
        panel->setWorkspace(info_->workspace());
        panel->setInfo(info_);
        panel->setInput(info_->input());
        panel->setFunction(info_->function());
        panel->setOptions(mod.options);
        panel->setSavedState(info_->state);
        panel->setCall(info_->call());
        panel->setRequests(info_->requests());
        panel->setSize(covering_.isValid() ? covering_ : size());
        if (covering_.isValid()) panel->setClip(true);
        panel->setParentItem(this);
    }
    if (object) component.completeCreate();
    const bool stuck = turn.stopped();
    if (!panel || component.isError() || stuck) {
        const QString text = stuck ? tr("打开时一直没有响应") : problem();
        delete context;
        delete object;
        return text;
    }

    if (plugins::outdated(mod)) emit api_->notified(tr("“%1”的 C++ 部分有更新，重新打开窗口后生效").arg(mod.title));
    connect(panel, &Panel::closeRequested, this, &PanelHost::closeRequested);
    connect(panel, &Panel::aboveRequested, this, [this](const QString& function, const QVariantMap& input) { api_->start(function, input, {}, info_); });
    connect(panel, &Panel::restartRequested, this, &PanelHost::restartRequested);
    connect(panel, &Panel::completeRequested, this, [this](const QVariantMap& output) {
        if (!answer("call.finish", "output", QJsonObject::fromVariantMap(output))) emit closeRequested();
    });
    connect(panel, &Panel::failRequested, this, [this](const QString& message) { answer("call.fail", "message", message); });
    connect(panel, &Panel::savedStateChanged, this, [this, panel] {
        if (info_->mod() == mod_) info_->state = panel->savedState();
        saveDelay_.start();
    });
    // 还没有可用的 mod 时，焦点先由 PanelHost 自己拿着
    const bool focused = hasActiveFocus() || (panel_ && panel_->hasActiveFocus()) || (substitute_ && substitute_->hasActiveFocus());
    discard();
    panel_ = panel;
    context_ = context;
    mod_ = mod.id;
    revision_ = mod.revision;
    lastStop_.invalidate();
    const auto retitle = [this, panel, name = mod.title] {
        if (info_) info_->setTitle(panel->title().isEmpty() ? name : panel->title());
    };
    connect(panel, &Panel::titleChanged, this, retitle);
    const auto redraw = [this, panel] {
        // 由标题栏显示，它在另一个目录中，因此换成完整的地址
        if (info_) info_->setIcon(panel->icon().isEmpty() ? QUrl() : qmlContext(panel)->resolvedUrl(panel->icon()));
    };
    connect(panel, &Panel::iconChanged, this, redraw);
    const auto refile = [this, panel] {
        if (info_) info_->setFile(panel->file());
    };
    connect(panel, &Panel::fileOpened, this, refile);
    const auto relist = [this, panel] {
        if (info_) info_->setShortcuts(panel->shortcuts());
    };
    connect(panel, &Panel::shortcutsChanged, this, relist);
    connect(panel, &Panel::statusChanged, this, &PanelHost::tell);
    connect(panel, &Panel::keepOpenChanged, this, &PanelHost::tellKeep);
    retitle();
    redraw();
    refile();
    relist();
    tellKeep();
    emit panelChanged();
    if (focused) takeFocus();
    return {};
}

void PanelHost::tellKeep() {
    if (!info_ || !panel_ || info_->id().isEmpty() || panel_->keepOpen() == info_->keeps) return;
    info_->keeps = panel_->keepOpen();
    api_->link()->request("panel.keep", {{"panel", info_->id()}, {"on", info_->keeps}}, nullptr);
}

void PanelHost::save() {
    saveDelay_.stop();
    if (info_ && api_ && panel_ && !info_->id().isEmpty())
        api_->workspaces()->savePanel(info_, mod_, panel_->savedState());
}
