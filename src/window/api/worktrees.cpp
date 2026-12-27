#include "worktrees.h"

#include <QJSEngine>
#include <QJsonObject>
#include <QtQml/qqml.h>

#include "server_link.h"

QJsonArray Worktrees::toRemove(const QVariantList& worktrees) {
    QJsonArray out;
    for (const QVariant& v : worktrees) {
        const QJsonObject t = QJsonObject::fromVariantMap(v.toMap());
        QJsonObject one{{"path", t["path"]}, {"project", t["project"]}};
        if (t.contains("machine")) one["machine"] = t["machine"];
        // 用户已经看到会丢失什么
        one["discard"] = t["changes"].toInt() > 0 || t["submodules"].toInt() > 0 || (t["commits"].toInt() > 0 && t["branch"].toString().isEmpty());
        out.append(one);
    }
    return out;
}

void Worktrees::list(const QString& folder, const QJSValue& done) {
    link_->request("worktree.list", {{"folder", folder}}, [this, done](const QJsonObject& ok, const QString& error) {
        QJSEngine* js = qjsEngine(this);
        if (js && done.isCallable()) done.call({error.isEmpty() ? js->toScriptValue(ok) : QJSValue(QJSValue::NullValue), error});
    });
}

void Worktrees::remove(const QVariantList& worktrees, const QJSValue& done) {
    link_->request("worktree.remove", {{"worktrees", toRemove(worktrees)}}, [done](const QJsonObject& ok, const QString& error) {
        if (done.isCallable()) done.call({error.isEmpty() ? ok["note"].toString() : error});
    });
}

void Worktrees::look(const QString& folder, const QJSValue& done) {
    link_->request("worktree.look", {{"folder", folder}}, [this, done](const QJsonObject& ok, const QString& error) {
        QJSEngine* js = qjsEngine(this);
        if (js && done.isCallable()) done.call({error.isEmpty() ? js->toScriptValue(ok) : QJSValue(QJSValue::NullValue)});
    });
}
