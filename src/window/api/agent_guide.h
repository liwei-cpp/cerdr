// 供 agent 阅读的说明：哪些功能会告诉 agent，是否需要询问用户。在 QML 中写作 Cerdr.guide。
#pragma once
#include <QJSValue>
#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <functional>

class ServerLink;
class QJsonObject;

class AgentGuide : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("使用 Cerdr.guide")
    Q_PROPERTY(QString agent READ agent NOTIFY changed)  // agent 的名称
    Q_PROPERTY(QString file READ file NOTIFY changed)    // 说明的位置
    // 适合 agent 使用的功能，每项有 id、title、description、mod（提供它的 mod 的名称）、approved（用户已经同意）
    Q_PROPERTY(QVariantList functions READ functions NOTIFY changed)
    Q_PROPERTY(bool installed READ installed NOTIFY changed)
    Q_PROPERTY(bool edited READ edited NOTIFY changed)  // 文件中不是 cerdr 写入的内容
    // 有新的功能，需要询问用户。同样的内容在窗口关闭之前只询问一次
    Q_PROPERTY(bool wanted READ wanted NOTIFY changed)
public:
    AgentGuide(ServerLink* link, QObject* parent);
    void load(std::function<void()> then);  // 取得以后调用 then

    QString agent() const { return agent_; }
    QString file() const { return file_; }
    QVariantList functions() const { return functions_; }
    bool installed() const { return installed_; }
    bool edited() const { return edited_; }
    bool wanted() const { return ask_ && revision_ != shown_; }

    // choice 为 install、later、never 或 remove。完成后调用 done(r)，失败时 r.error 是原因
    Q_INVOKABLE void answer(const QString& choice, const QJSValue& done = {});
    // 已经显示给用户，由窗口框架使用
    Q_INVOKABLE void markShown();

signals:
    void changed();

private:
    void apply(const QJsonObject& m);

    ServerLink* link_;
    QString agent_, file_, revision_, shown_;
    QVariantList functions_;
    bool installed_ = false, edited_ = false, ask_ = false;
};
