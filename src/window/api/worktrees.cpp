#include "worktrees.h"

#include <QJSEngine>
#include <QJsonObject>
#include <QtQml/qqml.h>

#include "server_link.h"

void Worktrees::look(const QString& folder, const QJSValue& done) {
    link_->request("worktree.look", {{"folder", folder}}, [this, done](const QJsonObject& ok, const QString& error) {
        QJSEngine* js = qjsEngine(this);
        if (js && done.isCallable()) done.call({error.isEmpty() ? js->toScriptValue(ok) : QJSValue(QJSValue::NullValue)});
    });
}
