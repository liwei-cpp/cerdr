#include <QDir>
#include <QQmlApplicationEngine>
#include <QStandardPaths>

#include "translator.h"
#include "watchdog.h"

int main(int argc, char** argv) {
    Application app(argc, argv);
    QGuiApplication::setApplicationName("cerdr");
    // 没有安装桌面文件时不能报这个名字，否则系统的门户服务会拒绝，并输出一条警告
    if (!QStandardPaths::locate(QStandardPaths::ApplicationsLocation, "cerdr.desktop").isEmpty())
        QGuiApplication::setDesktopFileName("cerdr");
    Translator::start();
    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    // 用法：cerdr-window [--safe] [目录]。目录用于新建工作区，默认为启动时所在的目录
    QStringList args = QCoreApplication::arguments().mid(1);
    const bool safe = args.removeAll("--safe") > 0;
    const QString folder = args.isEmpty() ? QDir::currentPath() : QDir(args[0]).absolutePath();
    engine.setInitialProperties({{"safe", safe}, {"folder", folder}});
    engine.loadFromModule("Cerdr.Shell", "Main");
    return app.exec();
}
