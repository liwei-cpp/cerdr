// mod 能使用的全部能力的入口，在 QML 中写作 Cerdr.xxx。
// 增加一种能力时，在这里增加一个对象（docs/architecture.md 第 1 节）。
#pragma once
#include <QObject>
#include <QtQml/qqmlregistration.h>

#include "agent_guide.h"
#include "catalog.h"
#include "server_link.h"
#include "terminals.h"
#include "theme.h"
#include "workspaces.h"

class QQmlEngine;

class CerdrApi : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(Cerdr)
    QML_SINGLETON
    Q_PROPERTY(Workspaces* workspaces READ workspaces CONSTANT)
    Q_PROPERTY(Terminals* terminals READ terminals CONSTANT)
    Q_PROPERTY(Theme* theme READ theme CONSTANT)
    Q_PROPERTY(AgentGuide* guide READ guide CONSTANT)
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY settingsChanged)  // 用户的 settings.json
    // 用户能打开的全部 mod，每项有 id、title、icon（可能为空）、multiple（能同时打开几个）和 scope
    Q_PROPERTY(QVariantList mods READ mods NOTIFY modsChanged)
    // 工具栏上的按钮：layout 指定的，然后是最近使用的。每项有 mod、function、title、icon、multiple
    Q_PROPERTY(QVariantList toolbar READ toolbar NOTIFY modsChanged)
    // 功能 → 使用它的快捷键，例如 "Ctrl+Shift+N"。没有快捷键的功能不在其中
    Q_PROPERTY(QVariantMap shortcuts READ shortcuts NOTIFY modsChanged)
public:
    explicit CerdrApi(QObject* parent = nullptr);
    // 与 object 属于同一个 QML 引擎的实例
    static CerdrApi* of(const QObject* object);
    static CerdrApi* of(QQmlEngine* engine);

    // 使用一个功能：由 cerdr 选择 mod，在当前工作区中打开面板
    Q_INVOKABLE void call(const QString& function, const QVariantMap& input = {});
    // 在当前工作区中打开一个 mod，并记为最近使用
    Q_INVOKABLE void open(const QString& mod);
    // 与按下工具栏按钮相同：没有显示时打开，已经显示时关闭。可以同时打开多个的 mod 总是再打开一个
    Q_INVOKABLE void toggle(const QString& mod, const QString& function = {});
    // 按触发规则处理一次点击：on 为 click.url 或 click.path，values 中是 url，或者 path 和 line
    Q_INVOKABLE void trigger(const QString& on, const QVariantMap& values);
    // 用来显示的路径，用户目录写成 ~
    Q_INVOKABLE QString shortPath(const QString& path) const;
    // 在窗口底部显示一条提示
    Q_INVOKABLE void notify(const QString& message) { emit notified(message); }

    Workspaces* workspaces() { return &workspaces_; }
    Terminals* terminals() { return &terminals_; }
    Theme* theme() { return &theme_; }
    AgentGuide* guide() { return &guide_; }
    QVariantMap settings() const { return settings_; }
    QVariantList mods() const { return catalog_.openable(); }
    QVariantList toolbar() const { return catalog_.toolbar(); }
    QVariantMap shortcuts() const;

    // 以下只供 C++ 使用，不提供给 mod
    ServerLink* link() { return &link_; }
    Catalog* catalog() { return &catalog_; }
    void connectServer(bool safe);
    // 执行一条触发规则
    void run(const QJsonObject& trigger, const QVariantMap& values);
    QPointer<PanelInfo> activePanel;  // 用户正在使用的面板
    QString startFolder;              // 启动时所在的目录

signals:
    void settingsChanged();
    void modsChanged();
    void notified(const QString& message);
    void operationRequested(const QString& function, const QVariantMap& input);  // cerdr 自己提供的功能
    void panelOpened(const QString& panel);           // 用户在工作区中打开了一个面板
    void panelCloseRequested(PanelInfo* panel);       // 关闭前可能要请用户确认
    void windowPanelOpened(const QJsonObject& info);  // 打开了整个窗口共用的面板

private:
    void openPanel(QJsonObject params);
    QVariant variable(const QString& name, const QVariantMap& values) const;

    ServerLink link_;
    Catalog catalog_;
    Terminals terminals_;
    Workspaces workspaces_;
    Theme theme_;
    AgentGuide guide_;
    QVariantMap settings_;
    bool safe_ = false;
};
