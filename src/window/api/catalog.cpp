#include "catalog.h"

#include "server_link.h"
#include "theme.h"
#include "translator.h"

Catalog::Catalog(ServerLink* link, QObject* parent) : QObject(parent), link_(link) {
    connect(link, &ServerLink::message, this, [this](const QJsonObject& m) {
        if (m["t"] == "catalog.changed") apply(m);
    });
}

void Catalog::load(bool safe, std::function<void()> then) {
    QJsonObject p{{"safe", safe}};
    if (const auto* t = Translator::current()) p["language"] = t->language();
    link_->request("catalog.get", p, [this, then = std::move(then)](const QJsonObject& ok, const QString& error) {
        if (error.isEmpty()) apply(ok);
        then();
    });
}

namespace {

// revision 变化后地址不同，这样会重新读取
QUrl fileUrl(const QString& path, const QString& revision) {
    if (path.isEmpty()) return {};
    QUrl url = QUrl::fromLocalFile(path);
    if (!revision.isEmpty()) url.setQuery(revision);
    return url;
}

QVariantMap valuesOf(const QJsonObject& options) {
    QVariantMap all;
    for (auto it = options.begin(); it != options.end(); ++it) {
        const QJsonObject o = it->toObject();
        const QString type = o["type"].toString(), revision = o["revision"].toString();
        QVariant& value = all[it.key()] = o["value"].toVariant();
        if (type == "path") {
            value = fileUrl(value.toString(), revision);
        } else if (type == "color") {
            value = Theme::parse(value.toString());  // Qt 的透明度写在前面
        } else if (type == "path[]") {
            QVariantList files = value.toList();
            for (QVariant& file : files) file = fileUrl(file.toString(), revision);
            value = files;
        }
    }
    return all;
}

QVariantMap partOf(const QJsonObject& written) {
    QVariantMap all;
    for (auto it = written.begin(); it != written.end(); ++it) {
        if (it->isObject()) all[it.key()] = partOf(it->toObject());
        else if (it.key() == "image") all[it.key()] = fileUrl(it->toString(), written["imageRevision"].toString());
        else if (it->isString() && it->toString().startsWith('#')) all[it.key()] = Theme::parse(it->toString());
        else all[it.key()] = it->toVariant();
    }
    return all;
}

QHash<QString, QVariantMap> partsOf(const QJsonObject& written) {
    QHash<QString, QVariantMap> all;
    for (auto it = written.begin(); it != written.end(); ++it) all.insert(it.key(), partOf(it->toObject()));
    return all;
}

}  // namespace

void Catalog::apply(const QJsonObject& m) {
    QHash<QString, ModInfo> mods;
    bool replaced = false;
    parts_ = {{QString(), partsOf(m["controls"].toObject()["parts"].toObject())}};
    openable_.clear();
    styles_.clear();
    const auto addStyle = [this](const QJsonObject& o, const QUrl& icon) {
        QVariantList earlier;
        for (const QJsonValue e : o["earlier"].toArray())
            earlier.append(QVariantMap{{"version", e["version"].toString()}, {"icon", fileUrl(e["icon"].toString(), {})}});
        styles_.append(QVariantMap{{"id", o["id"].toString()}, {"title", o["title"].toString()}, {"icon", icon}, {"from", o["style"].toString()}, {"earlier", earlier}});
    };
    addStyle(m["controls"].toObject(), {});  // 用于全部 mod，因此在最前面
    for (const auto& v : m["mods"].toArray()) {
        const QJsonObject o = v.toObject();
        const QString dir = o["dir"].toString() + '/', iconRevision = o["iconRevision"].toString();
        ModInfo i{o["id"].toString(), o["title"].toString(), o["revision"].toString(),
                  QUrl::fromLocalFile(dir + o["main"].toString()), fileUrl(o["icon"].toString(), iconRevision),
                  o["openable"].toBool(), o["multiple"].toBool(), o["bundled"].toBool(), o["problem"].toString(),
                  o["plugin"].toString(), o["pluginRevision"].toString(), valuesOf(o["options"].toObject())};
        if (i.openable) openable_.append(QVariantMap{{"id", i.id}, {"title", i.title}, {"icon", i.icon}, {"multiple", i.multiple},
                                                  {"scope", o["scope"].toString()}, {"description", o["description"].toString()}});
        if (o["adjustable"].toBool()) addStyle(o, i.icon);
        parts_.insert(i.id, partsOf(o["parts"].toObject()));
        const ModInfo* before = mod(i.id);
        replaced |= before && (before->revision != i.revision || before->main != i.main);
        mods.insert(i.id, i);
    }
    if (auto* t = Translator::current()) {
        QList<QPair<QString, QJsonObject>> own, others;  // 自带的在前
        for (const QJsonValue v : m["mods"].toArray())
            if (const QJsonObject texts = v["texts"].toObject(); !texts.isEmpty())
                (v["bundled"].toBool() ? own : others).append({v["id"].toString(), texts});
        t->setMods(own + others);
    }
    if (replaced) emit aboutToReplace();
    mods_ = mods;
    toolbar_.clear();
    for (const auto& v : m["toolbar"].toArray()) {
        const QJsonObject o = v.toObject();
        const ModInfo* i = mod(o["mod"].toString());
        const QString icon = o["icon"].toString();
        if (i) toolbar_.append(QVariantMap{{"mod", i->id}, {"function", o["function"]}, {"title", i->title}, {"multiple", i->multiple},
                                           {"icon", icon.isEmpty() ? i->icon : fileUrl(icon, m["layout"]["revision"].toString())}});
    }
    languages_.clear();
    for (const auto& v : m["languages"].toArray()) {
        const QVariantMap language = v.toObject().toVariantMap();
        for (const QString& ending : language["extensions"].toStringList()) languages_.insert(ending, language);
    }
    functions_.clear();
    for (const auto& v : m["functions"].toArray()) {
        const QJsonObject o = v.toObject(), input = o["input"].toObject();
        FunctionInfo f{o["title"].toString(), o["providers"].toVariant().toStringList(), {}, o["builtin"].toBool(), o["pinned"].toString(), o["confirm"].toBool()};
        for (auto it = input.begin(); it != input.end(); ++it)
            if (it.value().toObject()["required"].toBool()) f.required.append(it.key());
        functions_.insert(o["id"].toString(), f);
    }
    triggers_.clear();
    for (const auto& v : m["triggers"].toArray()) triggers_.append(v.toObject());
    window_ = m["layout"].toObject()["window"].toObject();
    bar_ = m["layout"].toObject()["bar"].toString();
    effects_ = m["layout"].toObject()["effects"].toVariant().toStringList();
    const QJsonObject layout = m["layout"].toObject();
    layout_ = {{"id", layout["id"].toString()}, {"adjusted", layout["adjusted"].toBool()},
               {"folded", layout["folded"].toBool()}, {"foldSide", window_["side"].toString()}, {"options", layout["options"].toArray().toVariantList()}};
    unusedStyles_ = layout["unused"].toVariant().toStringList();
    asks_ = layout["asks"].toBool();
    images_ = layout["images"].toObject().toVariantMap();
    layoutRevision_ = layout["revision"].toString();
    layouts_.clear();
    for (const auto& v : m["layouts"].toArray()) {
        QVariantMap one = v.toObject().toVariantMap();
        one["current"] = one["id"] == layout_["id"];
        layouts_.append(one);
    }
    settings_ = m["settings"].toObject().toVariantMap();
    theme_ = m["theme"].toObject().toVariantMap();
    problems_ = m["problems"].toVariant().toStringList();
    safe_ = m["safe"].toBool();
    emit changed();
}

const ModInfo* Catalog::mod(const QString& id) const {
    const auto it = mods_.constFind(id);
    return it != mods_.constEnd() ? &*it : nullptr;
}

QKeySequence Catalog::keysOf(const QJsonObject& trigger) {
    // Qt 对这些按键使用不同的名称
    static const QHash<QString, QString> names = {{"escape", "Esc"},   {"delete", "Del"},      {"insert", "Ins"},
                                                  {"pageup", "PgUp"},  {"pagedown", "PgDown"}, {"plus", "+"},
                                                  {"minus", "-"}};
    const QString on = trigger["on"].toString();
    if (!on.startsWith("key:")) return {};
    QStringList parts = on.mid(4).split('+');
    parts.last() = names.value(parts.last(), parts.last());
    return QKeySequence::fromString(parts.join('+'), QKeySequence::PortableText);
}

const FunctionInfo* Catalog::function(const QString& id) const {
    const auto it = functions_.constFind(id);
    return it != functions_.constEnd() ? &*it : nullptr;
}

QVariantMap Catalog::language(const QString& path) const {
    const QString name = path.section('/', -1);
    const qsizetype dot = name.lastIndexOf('.');
    return dot < 0 ? QVariantMap() : languages_.value(name.mid(dot).toLower());
}

QStringList Catalog::functionsOf(const QString& mod) const {
    QStringList all;
    for (auto it = functions_.begin(); it != functions_.end(); ++it)
        if (!it->confirms && it->providers.contains(mod)) all.append(it.key());
    return all;
}

QVariantMap Catalog::functions() const {
    QVariantMap all;
    for (auto it = functions_.begin(); it != functions_.end(); ++it)
        all.insert(it.key(), QVariantMap{{"title", it->title}, {"providers", it->providers}, {"pinned", it->pinned}});
    return all;
}
