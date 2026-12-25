// 已安装的 mod、功能、layout 和设置，内容来自 server，这里只保存一份。
// 选择和位置都由 server 决定，见 src/server/catalog_files.h。只供 C++ 使用。
#pragma once
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QUrl>
#include <QVariantMap>

class ServerLink;

struct ModInfo {
    QString id, title, revision;
    QUrl main;  // 入口 QML 文件
};

class Catalog : public QObject {
    Q_OBJECT
public:
    Catalog(ServerLink* link, QObject* parent);
    void load(bool safe);

    bool safe() const { return safe_; }
    const ModInfo* mod(const QString& id) const;
    // 依次尝试的 mod：指定的在前，然后是能提供该功能的
    QStringList candidates(const QString& mod, const QString& function) const;
    QJsonArray windowLayout() const { return windowLayout_; }
    QVariantMap settings() const { return settings_; }
    QStringList problems() const { return problems_; }

signals:
    void aboutToReplace();  // 有 mod 的文件变化了，旧的缓存不能再用
    void changed();

private:
    void apply(const QJsonObject& m);

    ServerLink* link_;
    QHash<QString, ModInfo> mods_;
    QHash<QString, QStringList> providers_;
    QJsonArray windowLayout_;
    QVariantMap settings_;
    QStringList problems_;
    bool safe_ = false;
};
