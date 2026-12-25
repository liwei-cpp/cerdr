// 窗口框架需要、但不提供给 mod 的内容：连接状态，以及整个窗口共用的面板。
#pragma once
#include <QQmlEngine>

#include "cerdr_api.h"

class Shell : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(bool safe READ safe NOTIFY catalogChanged)
    Q_PROPERTY(QStringList problems READ problems NOTIFY catalogChanged)
    Q_PROPERTY(ObjectList* panels READ panels CONSTANT)      // layout 指定的，例如列表
    Q_PROPERTY(ObjectList* overlays READ overlays CONSTANT)  // 临时打开的，盖住工作区，例如新建界面
public:
    static Shell* create(QQmlEngine* engine, QJSEngine*);
    Shell(QQmlEngine* engine, CerdrApi* api);

    bool connected() const { return api_->link()->ready(); }
    QString error() const { return api_->link()->error(); }
    bool safe() const { return api_->catalog()->safe(); }
    QStringList problems() const { return api_->catalog()->problems(); }
    ObjectList* panels() { return &panels_; }
    ObjectList* overlays() { return &overlays_; }

    // 连接后台程序，没有运行时先启动它
    Q_INVOKABLE void open(bool safe) { api_->open(safe); }
    Q_INVOKABLE void closePanel(PanelInfo* p);
    Q_INVOKABLE void closeWorkspace(WorkspaceInfo* w) { api_->workspaces()->closeNow(w); }
    Q_INVOKABLE void restartPanel(PanelInfo* p) { api_->workspaces()->restart(p); }

signals:
    void connectedChanged();
    void errorChanged();
    void catalogChanged();

private:
    void placePanels();
    static void clear(ObjectList& list);

    CerdrApi* api_;
    QJsonArray layout_;
    ObjectList panels_{"panel", this}, overlays_{"panel", this};
};
