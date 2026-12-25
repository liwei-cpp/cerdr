#include "cerdr_api.h"

#include <QDir>
#include <QQmlEngine>

CerdrApi::CerdrApi(QObject* parent)
    : QObject(parent), link_(this), catalog_(&link_, this), terminals_(&link_, this),
      workspaces_(&link_, &terminals_, this), theme_(this) {
    // 依次请求，工作区的内容到达时，它用到的终端和 mod 都已经就绪
    connect(&link_, &ServerLink::readyChanged, this, [this] {
        if (!link_.ready()) return;
        catalog_.load(safe_);
        terminals_.load();
        workspaces_.load();
    });
    connect(&terminals_, &Terminals::failed, this, &CerdrApi::notified);
    connect(&workspaces_, &Workspaces::failed, this, &CerdrApi::notified);
    connect(&catalog_, &Catalog::changed, this, [this] {
        if (settings_ == catalog_.settings()) return;
        settings_ = catalog_.settings();
        theme_.setTerminalFont(settings_["fontFamily"].toString());
        if (const qreal size = settings_["fontSize"].toReal(); size > 0) theme_.setTerminalFontSize(size);
        emit settingsChanged();
    });
}

QString CerdrApi::shortPath(const QString& path) const {
    const QString home = QDir::homePath();
    return path == home || path.startsWith(home + '/') ? '~' + path.mid(home.size()) : path;
}

void CerdrApi::open(bool safe) {
    safe_ = safe;
    link_.open();
}

void CerdrApi::call(const QString& function, const QVariantMap& input) {
    QJsonObject p = QJsonObject::fromVariantMap(terminals_.newSize());
    p["function"] = function;
    p["input"] = QJsonObject::fromVariantMap(input);
    if (const WorkspaceInfo* w = workspaces_.current()) p["workspace"] = w->id();
    link_.request("panel.open", p, [this](const QJsonObject& ok, const QString& error) {
        if (!error.isEmpty()) return emit notified(error);
        if (ok["scope"] == "window") emit windowPanelOpened(ok);
    });
}

CerdrApi* CerdrApi::of(QQmlEngine* engine) {
    return engine ? engine->singletonInstance<CerdrApi*>("Cerdr", "Cerdr") : nullptr;
}

CerdrApi* CerdrApi::of(const QObject* object) { return of(qmlEngine(object)); }
