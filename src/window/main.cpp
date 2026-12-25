#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QStandardPaths>

// ~/.config/cerdr/settings.json，例如
// {"fontFamily": "JetBrains Mono", "fontSize": 11,
//  "agents": [{"name": "Claude Code", "command": "claude"}]}   新建界面中的选项
static QVariantMap readSettings() {
    QFile f(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
            "/cerdr/settings.json");
    if (!f.open(QIODevice::ReadOnly)) return {};
    QJsonParseError e;
    const QJsonDocument d = QJsonDocument::fromJson(f.readAll(), &e);
    if (e.error != QJsonParseError::NoError)
        qWarning("%s 格式错误：%s", qPrintable(f.fileName()), qPrintable(e.errorString()));
    return d.object().toVariantMap();
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName("cerdr");
    // 没有安装桌面文件时不能报这个名字，否则系统的门户服务会拒绝，并输出一条警告
    if (!QStandardPaths::locate(QStandardPaths::ApplicationsLocation, "cerdr.desktop").isEmpty())
        QGuiApplication::setDesktopFileName("cerdr");
    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    // 新终端的工作目录：参数指定的目录，默认为启动时所在的目录
    const QStringList args = QCoreApplication::arguments();
    const QString cwd = args.size() > 1 ? QDir(args[1]).absolutePath() : QDir::currentPath();
    engine.setInitialProperties({{"settings", readSettings()}, {"cwd", cwd}});
    engine.loadFromModule("Cerdr.Window", "Main");
    return app.exec();
}
