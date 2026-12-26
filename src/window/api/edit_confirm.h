// “写入之前确认”的开关：agent 修改文件之前，先显示对比请用户决定。在 QML 中写作 Cerdr.confirm。
#pragma once
#include <QJSValue>
#include <QObject>
#include <QtQml/qqmlregistration.h>

class ServerLink;
class QJsonObject;

class EditConfirm : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("使用 Cerdr.confirm")
    Q_PROPERTY(QString agent READ agent NOTIFY changed)    // agent 的名称
    Q_PROPERTY(QString file READ file NOTIFY changed)      // 开关写在哪个文件里
    Q_PROPERTY(bool available READ available NOTIFY changed)  // 已经安装了这个 agent
    Q_PROPERTY(bool on READ on NOTIFY changed)
    // 用户还没有决定，需要询问。窗口关闭之前只询问一次
    Q_PROPERTY(bool wanted READ wanted NOTIFY changed)
public:
    EditConfirm(ServerLink* link, QObject* parent);
    void load();

    QString agent() const { return agent_; }
    QString file() const { return file_; }
    bool available() const { return available_; }
    bool on() const { return on_; }
    bool wanted() const { return ask_ && !shown_; }

    // 开启或关闭，用户同意后才能调用。完成后调用 done(错误说明)，成功时为空
    Q_INVOKABLE void set(bool on, const QJSValue& done = {});
    // 已经显示给用户，由窗口框架使用
    Q_INVOKABLE void markShown();

signals:
    void changed();

private:
    void apply(const QJsonObject& m);

    ServerLink* link_;
    QString agent_, file_;
    bool available_ = false, on_ = false, ask_ = false, shown_ = false;
};
