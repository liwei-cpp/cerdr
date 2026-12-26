#include "edit_confirm.h"

#include <QJsonObject>

#include "server_link.h"

EditConfirm::EditConfirm(ServerLink* link, QObject* parent) : QObject(parent), link_(link) {
    connect(link, &ServerLink::message, this, [this](const QJsonObject& m) {
        if (m["t"] == "confirm.changed") apply(m);
    });
}

void EditConfirm::load() {
    link_->request("confirm.get", {}, [this](const QJsonObject& ok, const QString& error) {
        if (error.isEmpty()) apply(ok);
    });
}

void EditConfirm::apply(const QJsonObject& m) {
    agent_ = m["agent"].toString();
    file_ = m["file"].toString();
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
    link_->request("confirm.set", {{"on", on}}, [done](const QJsonObject&, const QString& error) {
        if (done.isCallable()) done.call({error});
    });
}
