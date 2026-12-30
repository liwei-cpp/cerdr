// 一个面板启动的语言服务器。它们在后台运行，这里不断取得它们的消息；面板关闭时全部结束。
#pragma once
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QUuid>
#include <QVariantMap>

#include "server_link.h"

class LanguageServers : public QObject {
    Q_OBJECT
public:
    LanguageServers(ServerLink* link, QObject* parent) : QObject(parent), link_(link) {}
    ~LanguageServers() override;

    // language 是 catalog 中的语言支持。done 得到 server 和 root
    void start(const QString& machine, const QString& path, const QVariantMap& language, ServerLink::Callback done);
    void tell(const QString& server, const QString& message);
    void stop(const QString& server);

signals:
    void said(const QString& server, const QStringList& messages);
    void ended(const QString& server, const QString& reason);  // 与它断开时 reason 为空

private:
    void listen(const QString& server);

    QPointer<ServerLink> link_;
    // mod 重新加载时，新的面板先打开，旧的才关闭，不能用面板的编号，否则旧的会结束新的正在使用的
    const QString owner_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QHash<QString, QString> servers_;  // 编号 → 在哪台机器上
};
