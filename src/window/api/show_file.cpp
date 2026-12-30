#include "show_file.h"

#include <QDesktopServices>
#include <QFileInfo>
#include <QUrl>
#ifdef CERDR_DBUS
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#endif

void showFile(const QString& path) {
    QString above = QFileInfo(path).path();
    while (!QFileInfo::exists(above) && above != QFileInfo(above).path()) above = QFileInfo(above).path();
    const QUrl folder = QUrl::fromLocalFile(above);
    const auto open = [folder] { QDesktopServices::openUrl(folder); };
#ifdef CERDR_DBUS
    // 有的系统把“打开目录”交给终端等程序，因此先找文件管理器
    const QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return open();
    const bool exists = QFileInfo::exists(path);
    QDBusMessage ask = QDBusMessage::createMethodCall("org.freedesktop.FileManager1", "/org/freedesktop/FileManager1",
                                                      "org.freedesktop.FileManager1", exists ? "ShowItems" : "ShowFolders");
    ask << QStringList{(exists ? QUrl::fromLocalFile(path) : folder).toString(QUrl::FullyEncoded)} << QString();
    auto* waiting = new QDBusPendingCallWatcher(bus.asyncCall(ask));
    QObject::connect(waiting, &QDBusPendingCallWatcher::finished, waiting, [waiting, open] {
        waiting->deleteLater();
        if (QDBusPendingReply<>(*waiting).isError()) open();
    });
#else
    open();
#endif
}
