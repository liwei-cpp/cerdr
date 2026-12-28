// 窗口与本机 server 之间的连接。窗口对外的一切操作都经过这里，全部异步。
#pragma once
#include <QHash>
#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <QTimer>
#include <functional>

class ServerLink : public QObject {
    Q_OBJECT
public:
    using Callback = std::function<void(const QJsonObject& ok, const QString& error)>;

    explicit ServerLink(QObject* parent = nullptr);
    ~ServerLink() override;
    bool ready() const { return ready_; }
    QString error() const { return error_; }

    // 连接 server，没有运行时先启动它
    void open();
    // 回调参数为 (结果, 错误说明)，成功时错误说明为空。失败时结果中只有 code，是错误的种类
    void request(const QString& method, const QJsonObject& params, Callback done);
    void send(const QJsonObject& message);

signals:
    void readyChanged();
    void errorChanged();
    void message(const QJsonObject& m);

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
