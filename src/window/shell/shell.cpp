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
        clear(overlays_);
        overlays_.append(new PanelInfo(info, nullptr, this));
    });
}

void Shell::placePanels() {
    const QJsonArray layout = api_->catalog()->windowLayout();
    if (layout == layout_) return;
    layout_ = layout;
    clear(panels_);
    for (const auto& entry : layout) panels_.append(new PanelInfo(entry.toObject(), nullptr, this));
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
