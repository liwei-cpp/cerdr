#include "translator.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QPointer>

#include "common/language.h"
#include "common/paths.h"
#include "common/say.h"

namespace {

QPointer<Translator> current_;
constexpr const char* kName = "@name";  // 译文文件中，这种语言自己的名称

QString folder() { return QString::fromStdString(cerdr::bundledDir() + "/i18n/"); }
QJsonObject read(const QString& name) {
    QFile file(folder() + name);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

void add(QHash<QString, QString>& to, const QJsonObject& from) {
    for (auto it = from.begin(); it != from.end(); ++it)
        if (!to.contains(it.key())) to.insert(it.key(), it->toString());
}

}  // namespace

void Translator::start() {
    delete current_;
    current_ = new Translator(qApp);
    QCoreApplication::installTranslator(current_);
}

Translator* Translator::current() { return current_; }

Translator::Translator(QObject* parent) : QTranslator(parent), language_(QString::fromStdString(cerdr::interfaceLanguage())) {
    for (const std::string& name : cerdr::translationsFor(language_.toStdString())) {
        const QJsonObject found = read(QString::fromStdString(name) + ".json");
        for (auto it = found.begin(); it != found.end(); ++it) own_[it.key()] = *it;
    }
    own_.remove(kName);
    cerdr::setLanguage(language_.toStdString());  // 与后台程序共用的部分，例如启动它
    setMods({});
}

QVariantList Translator::languages() {
    QVariantList all{QVariantMap{{"id", "zh"}, {"name", "中文"}}};  // 原文就是中文，没有译文文件
    for (const QFileInfo& f : QDir(folder()).entryInfoList({"*.json"}, QDir::Files, QDir::Name)) {
        const QString id = f.completeBaseName();
        all += QVariantMap{{"id", id}, {"name", read(f.fileName()).value(kName).toString(id)}};
    }
    return all;
}

void Translator::setMods(const QList<QPair<QString, QJsonObject>>& mods) {
    texts_.clear();
    mods_.clear();
    add(texts_, own_);
    for (const auto& [id, texts] : mods) {
        add(texts_, texts);
        add(mods_[id], texts);
    }
}

QJsonObject Translator::all() const {
    QJsonObject all;
    for (auto it = texts_.begin(); it != texts_.end(); ++it) all.insert(it.key(), *it);
    return all;
}

QString Translator::translate(const char*, const char* source, const char* mod, int) const {
    const QString text = QString::fromUtf8(source);
    if (mod && *mod)
        if (const auto own = mods_.constFind(QString::fromUtf8(mod)); own != mods_.constEnd()) return own->value(text);
    return texts_.value(text);
}
