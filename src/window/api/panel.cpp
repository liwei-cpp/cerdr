#include "panel.h"

#include <QQmlEngine>

#include "cerdr_api.h"

void Panel::exec(const QVariantMap& what, const QJSValue& done) {
    QJsonObject p = QJsonObject::fromVariantMap(what);
    CerdrApi* api = CerdrApi::of(this);
    if (!api) return;
    const WorkspaceInfo* w = workspace_ ? workspace_.data() : api->workspaces()->current();
    if (w && !p.contains("cwd")) p["cwd"] = w->folder();
    ask("command.run", p, done);
}

void Panel::readFile(const QString& path, const QJSValue& done) {
    ask("file.read", {{"path", path}}, done);
}

void Panel::writeFile(const QVariantMap& what, const QJSValue& done) {
    ask("file.write", QJsonObject::fromVariantMap(what), done);
}

void Panel::ask(const QString& method, QJsonObject p, const QJSValue& done) {
    CerdrApi* api = CerdrApi::of(this);
    if (!api) return;
    const WorkspaceInfo* w = workspace_ ? workspace_.data() : api->workspaces()->current();
    if (w && !p.contains("machine")) p["machine"] = w->machine();
    api->link()->request(method, p, [self = QPointer(this), done](const QJsonObject& ok, const QString& error) {
        // 面板关闭后，回调中用到的内容已经失效
        QJSEngine* engine = self ? qmlEngine(self) : nullptr;
        if (!engine || !done.isCallable()) return;
        QVariantMap r = ok.toVariantMap();
        r["error"] = error;
        const Watchdog::Turn turn(self);
        const QJSValue thrown = done.call({engine->toScriptValue(r)});
        if (thrown.isError() && !engine->isInterrupted())
            qWarning("%s:%d: %s", qPrintable(thrown.property("fileName").toString()), thrown.property("lineNumber").toInt(),
                     qPrintable(thrown.toString()));
    });
}
