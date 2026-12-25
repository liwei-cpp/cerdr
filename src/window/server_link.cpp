#include "server_link.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJSEngine>
#include <QProcess>
#include <QVariantMap>

#include "common/paths.h"
#include "common/protocol.h"

ServerLink::ServerLink(QObject* parent) : QObject(parent) {
    retry_.setSingleShot(true);
    retry_.setInterval(20);
    connect(&retry_, &QTimer::timeout, this, &ServerLink::connectNow);
    connect(&socket_, &QLocalSocket::readyRead, this, &ServerLink::received);
    connect(&socket_, &QLocalSocket::disconnected, this, &ServerLink::lost);
    connect(&socket_, &QLocalSocket::connected, this, [this] {
        send({{"t", "hello"},
              {"protocol", cerdr::protocol::kVersion},
              {"role", "window"},
              {"caps", QJsonArray()}});
    });
    connect(&socket_, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError e) {
        if (e == QLocalSocket::PeerClosedError || ready_) return;
        if (!started_) {
            started_ = true;
            const QString program = QString::fromStdString(cerdr::siblingProgram("cerdr-server"));
            const QString dir = QString::fromStdString(cerdr::runtimeDir());
            if (!QProcess::startDetached(program, {"--daemon", "--dir", dir}))
                return setError(tr("无法启动 %1").arg(program));
        }
        if (++attempts_ > 250) return setError(tr("后台程序没有启动，请查看 server.log"));
        retry_.start();
    });
}

ServerLink::~ServerLink() {
    // 套接字析构时会发出断开通知，那时其它成员已经销毁
    socket_.disconnect(this);
}

void ServerLink::open() {
    if (ready_ || retry_.isActive()) return;
    attempts_ = 0;
    started_ = false;
    setError({});
    connectNow();
}

void ServerLink::connectNow() {
    socket_.connectToServer(QString::fromStdString(cerdr::socketPath(cerdr::runtimeDir())));
}

void ServerLink::setError(const QString& e) {
    if (error_ == e) return;
    error_ = e;
    emit errorChanged();
}

void ServerLink::send(const QJsonObject& m) {
    if (socket_.state() != QLocalSocket::ConnectedState) return;
    socket_.write(QJsonDocument(m).toJson(QJsonDocument::Compact) + '\n');
    socket_.flush();
}

void ServerLink::request(const QString& method, const QJsonObject& params, Callback done) {
    if (!ready_) {
        if (done) done({}, tr("没有连接到后台程序"));
        return;
    }
    const int id = nextId_++;
    pending_.insert(id, std::move(done));
    send({{"t", "req"}, {"id", id}, {"m", method}, {"p", params}});
}

void ServerLink::request(const QString& method, const QVariantMap& params, const QJSValue& done) {
    request(method, QJsonObject::fromVariantMap(params),
            [this, done](const QJsonObject& ok, const QString& error) {
                QJSEngine* js = qjsEngine(this);
                if (js && done.isCallable()) done.call({js->toScriptValue(ok.toVariantMap()), error});
            });
}

void ServerLink::received() {
    buffer_ += socket_.readAll();
    qsizetype begin = 0;
    for (qsizetype end; (end = buffer_.indexOf('\n', begin)) >= 0; begin = end + 1) {
        const QJsonObject m =
            QJsonDocument::fromJson(QByteArray::fromRawData(buffer_.constData() + begin, end - begin))
                .object();
        const QString type = m["t"].toString();
        if (type == "hello") {
            ready_ = true;
            emit readyChanged();
        } else if (type == "res") {
            const Callback done = pending_.take(m["id"].toInt());
            if (done) done(m["ok"].toObject(), m["err"].toObject()["message"].toString());
        } else {
            emit message(m);
            if (type != "term.screen" && type != "clipboard.write") emit event(m);
        }
    }
    buffer_.remove(0, begin);
}

void ServerLink::lost() {
    if (!ready_) return;
    ready_ = false;
    buffer_.clear();
    const auto pending = std::exchange(pending_, {});
    for (const Callback& done : pending)
        if (done) done({}, tr("与后台程序的连接已断开"));
    emit readyChanged();
}
