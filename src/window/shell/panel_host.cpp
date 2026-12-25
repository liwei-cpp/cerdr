#include "panel_host.h"

#include <QQmlComponent>
#include <QQmlEngine>

PanelHost::~PanelHost() {
    discard();
}

// 先使上下文失效，删除过程中其中的属性绑定就不会再计算，mod 不需要为此处理空值
void PanelHost::discard() {
    if (!panel_) return;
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
    if (!info_) return;
    connect(info_, &PanelInfo::modChanged, this, &PanelHost::choose);
    connect(info_, &PanelInfo::inputChanged, this, [this] {
        if (panel_) panel_->setInput(info_->input());
    });
    connect(info_, &PanelInfo::callChanged, this, [this] {
        if (panel_) panel_->setCall(info_->call());
    });
    choose();
}

void PanelHost::geometryChange(const QRectF& now, const QRectF& before) {
    QQuickItem::geometryChange(now, before);
    if (panel_) panel_->setSize(now.size());
}

void PanelHost::takeFocus() {
    QQuickItem* target = this;
    if (panel_) target = panel_->focusItem() ? panel_->focusItem() : panel_.data();
    target->forceActiveFocus();
}

void PanelHost::choose() {
    if (!info_) return;
    const ModInfo* mod = api_->catalog()->mod(info_->mod());
    if (!mod) {  // 已经卸载，也没有别的可以代替
        discard();
        mod_.clear();
        setProblem(tr("没有可以显示这里的 mod"));
        return emit panelChanged();
    }
    if (panel_ && mod->id == mod_ && mod->revision == revision_) return;
    const QString version = mod->id + '@' + mod->revision;
    if (version == failed_) return;
    const QString error = load(*mod);
    failed_ = error.isEmpty() ? QString() : version;
    setProblem(error.isEmpty() ? QString() : tr("“%1”有错误：%2").arg(mod->title, error));
    if (!error.isEmpty()) report(*mod, problem_);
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

bool PanelHost::answer(const QString& method, const QString& key, const QJsonValue& value) {
    if (!info_ || info_->call().isEmpty()) return false;
    api_->link()->request(method, {{"panel", info_->id()}, {key, value}},
                          [self = QPointer(this)](const QJsonObject&, const QString& error) {
                              if (self && !error.isEmpty()) emit self->failed(error);
                          });
    return true;
}

QString PanelHost::load(const ModInfo& mod) {
    QQmlEngine* engine = qmlEngine(this);
    QQmlComponent component(engine, mod.main);
    const auto problem = [&component] {
        if (!component.isError()) return tr("%1 的根元素必须是 Panel").arg(component.url().fileName());
        const QQmlError e = component.errors().constFirst();
        return QStringLiteral("%1 第 %2 行：%3").arg(e.url().fileName()).arg(e.line()).arg(e.description());
    };
    if (component.isError()) return problem();
    auto* context = new QQmlContext(engine->rootContext());
    QObject* object = component.beginCreate(context);
    auto* panel = qobject_cast<Panel*>(object);
    if (panel) {
        context->setParent(this);
        QQmlEngine::setObjectOwnership(panel, QQmlEngine::CppOwnership);
        panel->setParent(this);
        // 这时各个绑定还没有计算。不发出信号，这样 onInputChanged 只在以后真正变化时执行
        const QSignalBlocker quiet(panel);
        panel->setWorkspace(info_->workspace());
        panel->setTarget(info_->target());
        panel->setInput(info_->input());
        panel->setSavedState(info_->state);
        panel->setCall(info_->call());
        panel->setSize(size());
        panel->setParentItem(this);
    }
    if (object) component.completeCreate();
    if (!panel || component.isError()) {
        const QString text = problem();
        delete context;
        delete object;
        return text;
    }

    connect(panel, &Panel::closeRequested, this, &PanelHost::closeRequested);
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
    const bool focused = hasActiveFocus() || (panel_ && panel_->hasActiveFocus());
    discard();
    panel_ = panel;
    context_ = context;
    mod_ = mod.id;
    revision_ = mod.revision;
    const auto retitle = [this, panel, name = mod.title] {
        if (info_) info_->setTitle(panel->title().isEmpty() ? name : panel->title());
    };
    connect(panel, &Panel::titleChanged, this, retitle);
    retitle();
    emit panelChanged();
    if (focused) takeFocus();
    return {};
}

void PanelHost::save() {
    saveDelay_.stop();
    if (info_ && api_ && panel_ && !info_->id().isEmpty())
        api_->workspaces()->savePanel(info_, mod_, panel_->savedState());
}
