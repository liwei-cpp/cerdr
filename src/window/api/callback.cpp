#include "callback.h"

#include <QJSEngine>
#include <QVariantMap>

bool giveResult(const QObject* owner, const QJSValue& done, const QJsonObject& ok, const QString& error, bool warns) {
    QJSEngine* engine = qjsEngine(owner);
    if (!engine || !done.isCallable()) return false;
    QVariantMap r = ok.toVariantMap();
    r["error"] = error;
    const QJSValue thrown = done.call({engine->toScriptValue(r)});
    if (!thrown.isError()) return true;
    if (warns && !engine->isInterrupted())
        qWarning("%s:%d: %s", qPrintable(thrown.property("fileName").toString()), thrown.property("lineNumber").toInt(),
                 qPrintable(thrown.toString()));
    return false;
}
