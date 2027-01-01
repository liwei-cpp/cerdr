#include "shell.h"

#include <QJSEngine>
#include <QJsonArray>
#include <QtQml/qqml.h>

Shell* Shell::create(QQmlEngine* engine, QJSEngine*) {
    CerdrApi* api = CerdrApi::of(engine);
    api->watchdog()->watch(engine);
    return new Shell(engine, api);
}

Shell::Shell(QQmlEngine* engine, CerdrApi* api) : engine_(engine), api_(api) {
    connect(api->link(), &ServerLink::readyChanged, this, &Shell::connectedChanged);
    connect(api->link(), &ServerLink::errorChanged, this, &Shell::errorChanged);
    // 已经显示的界面不受影响，之后加载的使用新的文件
    connect(api->catalog(), &Catalog::aboutToReplace, engine, [engine] { engine->clearComponentCache(); });
    connect(api->catalog(), &Catalog::changed, this, [this] {
        placePanels();
        updateBars();
        emit catalogChanged();
        if (const QStringList now = api_->catalog()->effects(); now != effects_) {
            effects_ = now;
            emit effectsChanged();
        }
    });
    connect(api->watchdog(), &Watchdog::stopped, this, [api](const QString& mod) {
        if (mod.isEmpty()) emit api->notified(tr("有 mod 一直没有响应，已经中断它正在做的事"));
    });
    connect(api, &CerdrApi::windowPanelOpened, this, [this](const QJsonObject& info, PanelInfo* above) {
        const auto at = [this](qsizetype n) { return static_cast<PanelInfo*>(overlays_.items().value(n)); };
        const auto creates = [](const QString& function) { return function == "workspace.new"; };
        // 没有工作区时，新建的界面一直留着，别的盖在它的上面，关掉以后回到它
        const bool home = !api_->workspaces()->current() && at(0) && creates(at(0)->function());
        const bool renew = home && creates(info["function"].toString());
        // 再按一次同样的快捷键或按钮就关闭
        PanelInfo* shown = at(overlays_.count() - 1);
        if (shown && shown->mod() == info["mod"].toString() && !renew) return closePanel(shown);
        const qsizetype under = above ? overlays_.items().indexOf(above) + 1 : 0;  // 已经关掉了时是 0
        clear(overlays_, std::max<qsizetype>(under, home && !renew ? 1 : 0));
        overlays_.append(new PanelInfo(info, nullptr, this));
    });
}

void Shell::placePanels() {
    const QJsonArray layout = api_->catalog()->window()["panels"].toArray();
    if (layout == layout_) return;
    layout_ = layout;
    // 只是换了 mod 时，其余的面板保持不变
    if (layout.size() == panels_.count()) {
        for (qsizetype i = 0; i < layout.size(); ++i)
            static_cast<PanelInfo*>(panels_.items()[i])->update(layout[i].toObject());
        return;
    }
    clear(panels_);
    for (const auto& entry : layout) panels_.append(new PanelInfo(entry.toObject(), nullptr, this));
}

PanelInfo* Shell::attached(PanelInfo* p, const QString& function, const QString& mod) {
    for (auto* i : p->findChildren<PanelInfo*>(Qt::FindDirectChildrenOnly))
        if (i->function() == function && (!function.isEmpty() || i->mod() == mod)) return i;
    return new PanelInfo({{"function", function}, {"mod", mod}}, p->workspace(), p, p);
}

void Shell::updateBars() {
    for (QObject* w : api_->workspaces()->items())
        for (QObject* p : static_cast<WorkspaceInfo*>(w)->panels()->items())
            for (auto* i : p->findChildren<PanelInfo*>(Qt::FindDirectChildrenOnly))
                if (i->function() == "panel.bar") i->setMod(api_->catalog()->bar());
}

QVariantList Shell::shortcuts() const {
    QVariantList list;
    const auto& triggers = api_->catalog()->triggers();
    for (int i = 0; i < triggers.size(); ++i)
        if (const QKeySequence keys = Catalog::keysOf(triggers[i]); !keys.isEmpty())
            list.append(QVariantMap{{"keys", keys.toString()}, {"index", i}});
    return list;
}

void Shell::worktreesOf(WorkspaceInfo* w, const QJSValue& done) {
    api_->workspaces()->worktreesOf(w, [this, done](const QJsonArray& list) {
        if (QJSEngine* js = qjsEngine(this)) done.call({js->toScriptValue(list)});
    });
}

void Shell::useLayout(const QString& name, const QJSValue& done) {
    api_->link()->request("layout.use", {{"name", name}}, [done](const QJsonObject&, const QString& error) { done.call({error}); });
}

void Shell::setLayoutOption(const QString& name, const QVariant& value, const QJSValue& done) {
    api_->link()->request("layout.set", {{"name", name}, {"value", QJsonValue::fromVariant(value)}},
                          [done](const QJsonObject&, const QString& error) { done.call({error}); });
}

void Shell::resetLayoutOptions(const QJSValue& done) {
    api_->link()->request("layout.reset", {}, [done](const QJsonObject&, const QString& error) { done.call({error}); });
}

void Shell::installMods(const QString& layout, const QStringList& mods, const QJSValue& done) {
    api_->link()->request("layout.install", {{"name", layout}, {"mods", QJsonArray::fromStringList(mods)}}, [this, done](const QJsonObject& ok, const QString& error) {
        if (QJSEngine* js = qjsEngine(this))
            done.call({js->toScriptValue(ok["installed"].toArray()), js->toScriptValue(ok["failed"].toArray()), error});
    });
}

void Shell::packages(const QString& what, const QJsonObject& given, const QJSValue& done) {
    api_->link()->request("package." + what, given, [this, done](const QJsonObject& ok, const QString& error) {
        if (QJSEngine* js = qjsEngine(this)) done.call({js->toScriptValue(ok), error});
    });
}

void Shell::closePanel(PanelInfo* p) {
    if (p->workspace()) return api_->workspaces()->closePanel(p);
    for (ObjectList* list : {&panels_, &overlays_}) list->take(p);
    p->deleteLater();
}

void Shell::clear(ObjectList& list, qsizetype keep) {
    const auto items = list.items().mid(keep);
    for (QObject* o : items) {
        list.take(o);
        o->deleteLater();
    }
}
