// mod 能使用的全部能力的入口，在 QML 中写作 Cerdr.xxx。
// 增加一种能力时，在这里增加一个对象（docs/architecture.md 第 1 节）。
#pragma once
#include <QObject>
#include <QtQml/qqmlregistration.h>

#include "server_link.h"
#include "terminals.h"
#include "theme.h"

class QQmlEngine;

class CerdrApi : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(Cerdr)
    QML_SINGLETON
    Q_PROPERTY(Terminals* terminals READ terminals CONSTANT)
    Q_PROPERTY(Theme* theme READ theme CONSTANT)
public:
    explicit CerdrApi(QObject* parent = nullptr)
        : QObject(parent), link_(this), terminals_(&link_, this), theme_(this) {}
    // 与 object 属于同一个 QML 引擎的实例
    static CerdrApi* of(const QObject* object);
    static CerdrApi* of(QQmlEngine* engine);

    Terminals* terminals() { return &terminals_; }
    Theme* theme() { return &theme_; }
    // 与 server 的连接，只供 C++ 使用，不提供给 mod
    ServerLink* link() { return &link_; }

private:
    ServerLink link_;
    Terminals terminals_;
    Theme theme_;
};
