// 窗口与本机 server 之间的连接。窗口对外的一切操作都经过这里，全部异步。
#pragma once
#include <QHash>
#include <QJSValue>
#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>
#include <functional>

class ServerLink : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
public:
    using Callback = std::function<void(const QJsonObject& ok, const QString& error)>;

    explicit ServerLink(QObject* parent = nullptr);
    ~ServerLink() override;
    bool ready() const { return ready_; }
    QString error() const { return error_; }

    // 连接 server，没有运行时先启动它
    Q_INVOKABLE void open();
    // 回调参数为 (结果, 错误说明)，成功时错误说明为空
    Q_INVOKABLE void request(const QString& method, const QVariantMap& params, const QJSValue& done);
    void request(const QString& method, const QJsonObject& params, Callback done);
    void send(const QJsonObject& message);

signals:
    void readyChanged();
    void errorChanged();
    void message(const QJsonObject& m);
    // 除画面以外的消息，供 QML 使用；画面数量大，转换成 JS 对象会拖慢显示
    void event(const QJsonObject& m);

private:
    void connectNow();
    void received();
    void lost();
    void setError(const QString& e);

    QLocalSocket socket_;
    QTimer retry_;
    QByteArray buffer_;
    QHash<int, Callback> pending_;
    int nextId_ = 1, attempts_ = 0;
    bool ready_ = false, started_ = false;
    QString error_;
};
