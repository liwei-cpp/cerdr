#include "agent_guide.h"

#include <QJsonArray>
#include <QJsonObject>

#include "callback.h"
#include "server_link.h"

AgentGuide::AgentGuide(ServerLink* link, QObject* parent) : QObject(parent), link_(link) {
    connect(link, &ServerLink::message, this, [this](const QJsonObject& m) {
        if (m["t"] == "guide.changed") apply(m);
    });
}

void AgentGuide::load(std::function<void()> then) {
    link_->request("guide.get", {}, [this, then = std::move(then)](const QJsonObject& ok, const QString& error) {
        if (error.isEmpty()) apply(ok);
        then();
    });
}

void AgentGuide::apply(const QJsonObject& m) {
    agent_ = m["agent"].toString();
    file_ = m["file"].toString();
    functions_ = m["functions"].toArray().toVariantList();
    installed_ = m["installed"].toBool();
    edited_ = m["edited"].toBool();
    ask_ = m["ask"].toBool();
    revision_ = m["revision"].toString();
    emit changed();
}

void AgentGuide::markShown() {
    shown_ = revision_;
    emit changed();
}

void AgentGuide::answer(const QString& choice, const QJSValue& done) {
    link_->request("guide.answer", {{"choice", choice}, {"revision", revision_}},
                   [this, done](const QJsonObject& ok, const QString& error) {
                       giveResult(this, done, ok, error);
                   });
}
