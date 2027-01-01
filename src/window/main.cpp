#include <QDir>
#include <QLoggingCategory>
#include <QQmlApplicationEngine>
#include <QStandardPaths>

#include "translator.h"
#include "watchdog.h"

int main(int argc, char** argv) {
    // Wayland 上切换面板时，Qt 会重复通知输入法，每次输出一条警告，没有影响。需要看时设置环境变量 QT_LOGGING_RULES，它优先
    QLoggingCategory::setFilterRules("qt.qpa.wayland.textinput.warning=false");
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
