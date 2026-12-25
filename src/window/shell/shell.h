// 窗口框架需要、但不提供给 mod 的内容：与后台程序的连接状态。
#pragma once
#include <QQmlEngine>

#include "cerdr_api.h"

class Shell : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
public:
    static Shell* create(QQmlEngine* engine, QJSEngine*) { return new Shell(CerdrApi::of(engine)->link()); }
    explicit Shell(ServerLink* link) : link_(link) {
        connect(link, &ServerLink::readyChanged, this, &Shell::connectedChanged);
        connect(link, &ServerLink::errorChanged, this, &Shell::errorChanged);
    }
    bool connected() const { return link_->ready(); }
    QString error() const { return link_->error(); }
    // 连接后台程序，没有运行时先启动它
    Q_INVOKABLE void open() { link_->open(); }

signals:
    void connectedChanged();
    void errorChanged();

private:
    ServerLink* link_;
};
