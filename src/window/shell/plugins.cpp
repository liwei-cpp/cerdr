#include "plugins.h"

#include <QCoreApplication>
#include <QDir>
#include <QHash>
#include <QLibrary>
#include <QPluginLoader>
#include <QQmlEngine>

#include "catalog.h"

namespace plugins {
namespace {

QString tr(const char* text) { return QCoreApplication::translate("plugins", text); }

QDir folderOf(const ModInfo& mod) {
    return QDir(QFileInfo(mod.main.toLocalFile()).path() + '/' + mod.plugin);
}

bool loaded(const QDir& folder) {
    for (const QFileInfo& f : folder.entryInfoList(QDir::Files))
        if (QLibrary::isLibrary(f.fileName()) && QPluginLoader(f.filePath()).isLoaded()) return true;
    return false;
}

}  // namespace

QString prepare(QQmlEngine* engine, const ModInfo& mod) {
    if (mod.plugin.isEmpty()) return {};
    const QDir folder = folderOf(mod);
    // Qt 找不到一个模块时会一直记住，编译好以后也不再找，因此不让它去试
    if (!folder.exists("qmldir")) return tr("它的 C++ 部分还没有编译，找不到 %1/qmldir").arg(mod.plugin);
    const QString path = QFileInfo(folder.path()).path();
    if (!engine->importPathList().contains(path)) engine->addImportPath(path);
    return {};
}

QString explain(const ModInfo& mod, const QString& problem) {
    if (mod.plugin.isEmpty()) return problem;
    if (outdated(mod)) return problem + tr("。它的 C++ 部分有更新，重新打开窗口后生效");
    if (problem.contains(folderOf(mod).path())) return problem + tr("。需要重新编译它的 C++ 部分");
    return problem;
}

bool outdated(const ModInfo& mod) {
    static QHash<QString, QString> used;  // mod → 加载时的版本
    if (mod.plugin.isEmpty() || !loaded(folderOf(mod))) return false;
    QString& revision = used[mod.id];
    if (revision.isEmpty()) revision = mod.pluginRevision;
    return revision != mod.pluginRevision;
}

}  // namespace plugins
