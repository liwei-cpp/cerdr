#include "language_servers.h"

#include <QJsonArray>
#include <QJsonObject>

LanguageServers::~LanguageServers() {
    const QStringList all = servers_.keys();
    for (const QString& server : all) stop(server);
}

void LanguageServers::start(const QString& on, const QString& path, const QVariantMap& language, ServerLink::Callback done) {
    const QString machine = on.isEmpty() ? QString("local") : on;
    QJsonObject p{{"machine", machine}, {"file", path}, {"owner", owner_}, {"argv", QJsonArray::fromVariantList(language["server"].toList())},
                  {"needs", QJsonArray::fromVariantList(language["needs"].toList())}};
    link_->request("language.start", p, [self = QPointer(this), link = link_, machine, done](const QJsonObject& ok, const QString& error) {
        const QString server = ok["server"].toString();
        // 期间面板关闭了
        if (!self && error.isEmpty() && link) return link->request("language.stop", {{"server", server}, {"machine", machine}}, {});
        if (!self) return;
        const bool isNew = error.isEmpty() && !self->servers_.contains(server);
        if (isNew) self->servers_.insert(server, machine);
        done(ok, error);
        if (self && isNew) self->listen(server);
    });
}

// 一直有一个读取在等着，有消息时立即得到应答
void LanguageServers::listen(const QString& server) {
    const auto it = servers_.constFind(server);
    if (it == servers_.cend() || !link_) return;
    link_->request("language.read", {{"server", server}, {"machine", *it}}, [self = QPointer(this), server](const QJsonObject& ok, const QString& error) {
        if (!self || !self->servers_.contains(server)) return;
        if (const QStringList messages = ok["messages"].toVariant().toStringList(); !messages.isEmpty()) emit self->said(server, messages);
        if (!self) return;
        if (error.isEmpty() && !ok.contains("ended")) return self->listen(server);
        if (!self->servers_.remove(server)) return;
        const QJsonObject end = ok["ended"].toObject();
        const QString why = end["message"].toString();
        emit self->ended(server, end.isEmpty() ? QString() : why.isEmpty() ? tr("退出代码 %1").arg(end["code"].toInt()) : why);
    });
}

void LanguageServers::tell(const QString& server, const QString& message) {
    const auto it = servers_.constFind(server);
    if (it != servers_.cend() && link_) link_->request("language.send", {{"server", server}, {"machine", *it}, {"message", message}}, {});
}

void LanguageServers::stop(const QString& server) {
    const auto it = servers_.constFind(server);
    if (it == servers_.cend()) return;
    if (link_) link_->request("language.stop", {{"server", server}, {"machine", *it}}, {});
    servers_.erase(it);
}
