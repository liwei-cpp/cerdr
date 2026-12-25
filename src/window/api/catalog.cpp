#include "catalog.h"

#include "server_link.h"

Catalog::Catalog(ServerLink* link, QObject* parent) : QObject(parent), link_(link) {
    connect(link, &ServerLink::message, this, [this](const QJsonObject& m) {
        if (m["t"] == "catalog.changed") apply(m);
    });
}

void Catalog::load(bool safe) {
    link_->request("catalog.get", {{"safe", safe}}, [this](const QJsonObject& ok, const QString& error) {
        if (error.isEmpty()) apply(ok);
    });
}

void Catalog::apply(const QJsonObject& m) {
    QHash<QString, ModInfo> mods;
    bool replaced = false;
    for (const auto& v : m["mods"].toArray()) {
        const QJsonObject o = v.toObject();
        ModInfo i{o["id"].toString(), o["title"].toString(), o["revision"].toString(),
                  QUrl::fromLocalFile(o["dir"].toString() + '/' + o["main"].toString())};
        const ModInfo* before = mod(i.id);
        replaced |= before && (before->revision != i.revision || before->main != i.main);
        mods.insert(i.id, i);
    }
    if (replaced) emit aboutToReplace();
    mods_ = mods;
    providers_.clear();
    for (const auto& v : m["functions"].toArray())
        providers_.insert(v.toObject()["id"].toString(), v.toObject()["providers"].toVariant().toStringList());
    windowLayout_ = m["layout"].toObject()["window"].toArray();
    settings_ = m["settings"].toObject().toVariantMap();
    problems_ = m["problems"].toVariant().toStringList();
    safe_ = m["safe"].toBool();
    emit changed();
}

const ModInfo* Catalog::mod(const QString& id) const {
    const auto it = mods_.constFind(id);
    return it != mods_.constEnd() ? &*it : nullptr;
}

QStringList Catalog::candidates(const QString& mod, const QString& function) const {
    QStringList ids = providers_.value(function);
    if (!mod.isEmpty()) {
        ids.removeAll(mod);
        ids.prepend(mod);
    }
    return ids;
}
