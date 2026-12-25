#include "panel_host.h"

#include <QQmlComponent>
#include <QQmlEngine>

PanelHost::~PanelHost() {
    if (saveDelay_.isActive()) save();
    discard();
}

// 先使上下文失效，删除过程中其中的属性绑定就不会再计算，mod 不需要为此处理空值
void PanelHost::discard() {
    if (!panel_) return;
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
    const Catalog& catalog = *api_->catalog();
    QString problem = tr("没有可以使用的 mod");
    for (const QString& id : catalog.candidates(info_->mod(), info_->function())) {
        const ModInfo* mod = catalog.mod(id);
        if (!mod) continue;
        if (panel_ && id == mod_ && mod->revision == revision_) return;
        const QString version = id + '@' + mod->revision;
        if (!failed_.contains(version)) {
            const QString error = load(*mod);
            if (error.isEmpty()) {
                if (broken_ == id) {
                    broken_.clear();
                    emit failed({});
                }
                return;
            }
            failed_.insert(version);
            broken_ = id;
            problem = tr("“%1”有错误：%2").arg(mod->title, error);
            emit failed(problem);
        }
        if (panel_ && id == mod_) return;  // 保留上一个可用版本
    }
    if (panel_ && catalog.mod(mod_)) return;
    // 不能让调用者一直等下去
    answer("call.fail", "message", problem);
    if (!panel_) return;
    // 正在显示的 mod 已经卸载，也没有别的可以代替
    discard();
    mod_.clear();
    emit panelChanged();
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
        info_->state = panel->savedState();
        saveDelay_.start();
    });
    const bool focused = panel_ && panel_->hasActiveFocus();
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
    if (info_ && api_ && info_->workspace()) api_->workspaces()->savePanel(info_);
}
