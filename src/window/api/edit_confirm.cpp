#include "edit_confirm.h"

#include <QJsonObject>

#include "callback.h"
#include "server_link.h"

EditConfirm::EditConfirm(ServerLink* link, QObject* parent) : QObject(parent), link_(link) {
    connect(link, &ServerLink::message, this, [this](const QJsonObject& m) {
        if (loaded_ && m["t"] == "confirm.changed") apply(m);
    });
}

void EditConfirm::load() {
    loaded_ = true;
    link_->request("confirm.get", {}, [this](const QJsonObject& ok, const QString& error) {
        if (error.isEmpty()) apply(ok);
    });
}

void EditConfirm::apply(const QJsonObject& m) {
    agent_ = m["agent"].toString();
    available_ = m["available"].toBool();
    on_ = m["on"].toBool();
    ask_ = m["ask"].toBool();
    emit changed();
}

void EditConfirm::markShown() {
    shown_ = true;
    emit changed();
}

void EditConfirm::set(bool on, const QJSValue& done) {
    link_->request("confirm.set", {{"on", on}}, [this, done](const QJsonObject& ok, const QString& error) {
        giveResult(this, done, ok, error);
    });
}
