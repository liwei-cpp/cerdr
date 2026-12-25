// mod 能使用的全部能力的入口，在 QML 中写作 Cerdr.xxx。
// 增加一种能力时，在这里增加一个对象（docs/architecture.md 第 1 节）。
#pragma once
#include <QObject>
#include <QtQml/qqmlregistration.h>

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
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY settingsChanged)  // 用户的 settings.json
public:
    explicit CerdrApi(QObject* parent = nullptr);
    // 与 object 属于同一个 QML 引擎的实例
    static CerdrApi* of(const QObject* object);
    static CerdrApi* of(QQmlEngine* engine);

    // 使用一个功能：由 cerdr 选择 mod，在当前工作区中打开面板。返回结果在 3.4 中加入
    Q_INVOKABLE void call(const QString& function, const QVariantMap& input = {});
    // 用来显示的路径，用户目录写成 ~
    Q_INVOKABLE QString shortPath(const QString& path) const;
    // 在窗口底部显示一条提示
    Q_INVOKABLE void notify(const QString& message) { emit notified(message); }

    Workspaces* workspaces() { return &workspaces_; }
    Terminals* terminals() { return &terminals_; }
    Theme* theme() { return &theme_; }
    QVariantMap settings() const { return settings_; }

    // 以下只供 C++ 使用，不提供给 mod
    ServerLink* link() { return &link_; }
    Catalog* catalog() { return &catalog_; }
    void open(bool safe);  // 连接 server

signals:
    void settingsChanged();
    void notified(const QString& message);
    void windowPanelOpened(const QJsonObject& info);  // 打开了整个窗口共用的面板

private:
    ServerLink link_;
    Catalog catalog_;
    Terminals terminals_;
    Workspaces workspaces_;
    Theme theme_;
    QVariantMap settings_;
    bool safe_ = false;
};
