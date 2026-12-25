#include "cerdr_api.h"

#include <QQmlEngine>

CerdrApi* CerdrApi::of(QQmlEngine* engine) {
    return engine ? engine->singletonInstance<CerdrApi*>("Cerdr", "Cerdr") : nullptr;
}

CerdrApi* CerdrApi::of(const QObject* object) { return of(qmlEngine(object)); }
