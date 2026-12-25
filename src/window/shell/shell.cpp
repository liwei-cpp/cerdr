#include "shell.h"

Shell* Shell::create(QQmlEngine* engine, QJSEngine*) { return new Shell(engine, CerdrApi::of(engine)); }

Shell::Shell(QQmlEngine* engine, CerdrApi* api) : api_(api) {
    connect(api->link(), &ServerLink::readyChanged, this, &Shell::connectedChanged);
    connect(api->link(), &ServerLink::errorChanged, this, &Shell::errorChanged);
    // 已经显示的界面不受影响，之后加载的使用新的文件
    connect(api->catalog(), &Catalog::aboutToReplace, engine, [engine] { engine->clearComponentCache(); });
    connect(api->catalog(), &Catalog::changed, this, [this] {
        placePanels();
        emit catalogChanged();
    });
    connect(api, &CerdrApi::windowPanelOpened, this, [this](const QJsonObject& info) {
        // 再按一次同样的快捷键或按钮就关闭
        const auto* shown = overlays_.count() ? static_cast<PanelInfo*>(overlays_.items().constFirst()) : nullptr;
        const bool again = shown && shown->mod() == info["mod"].toString() && api_->workspaces()->current();
        clear(overlays_);
        if (again) return;
        overlays_.append(new PanelInfo(info, nullptr, this));
    });
}

void Shell::placePanels() {
    const QJsonArray layout = api_->catalog()->windowLayout();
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

QVariantList Shell::shortcuts() const {
    QVariantList list;
    const auto& triggers = api_->catalog()->triggers();
    for (int i = 0; i < triggers.size(); ++i)
        if (const QKeySequence keys = Catalog::keysOf(triggers[i]); !keys.isEmpty())
            list.append(QVariantMap{{"keys", keys.toString()}, {"index", i}});
    return list;
}

void Shell::closePanel(PanelInfo* p) {
    if (p->workspace()) return api_->workspaces()->closePanel(p);
    for (ObjectList* list : {&panels_, &overlays_}) list->take(p);
    p->deleteLater();
}

void Shell::clear(ObjectList& list) {
    const auto items = list.items();
    for (QObject* o : items) {
        list.take(o);
        o->deleteLater();
    }
}
