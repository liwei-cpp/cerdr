// 所有终端及其中 agent 的状态。协议的 JSON 只在这里转换，不提供给 mod。
#pragma once
#include <QHash>
#include <QJsonObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include "object_list.h"
#include "status.h"

class ServerLink;
class Terminals;

// 一个终端。每个属性单独通知变化，界面只重新计算用到的部分
class TerminalInfo : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(Terminal)
    QML_UNCREATABLE("从 Cerdr.terminals 取得")
    Q_PROPERTY(QString address READ address CONSTANT)
    Q_PROPERTY(QString name READ name NOTIFY nameChanged)    // 用户起的名字，可能为空
    Q_PROPERTY(QString label READ label NOTIFY labelChanged)  // 用来显示的名字
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)  // 其中的程序设置的标题，可能为空
    Q_PROPERTY(QString command READ command NOTIFY commandChanged)
    Q_PROPERTY(QString cwd READ cwd NOTIFY cwdChanged)
    Q_PROPERTY(QString branch READ branch NOTIFY branchChanged)
    // 所属的项目：git 仓库的目录，各个 worktree 都算主仓库；不在仓库中时与 cwd 相同
    Q_PROPERTY(QString project READ project NOTIFY projectChanged)
    // git 仓库的工作目录的根，worktree 是它自己的目录；不在仓库中时为空
    Q_PROPERTY(QString repo READ repo NOTIFY repoChanged)
    // 在做什么，格式与面板的状态相同，各项见 status.h
    Q_PROPERTY(QVariantMap status READ statusMap NOTIFY statusChanged)
    Q_PROPERTY(bool agent READ agent NOTIFY statusChanged)  // 其中的程序会报告自己的状态，也就是 agent
    // 前台有没有程序在运行，以及它的名称；停在命令提示符时没有
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(QString program READ program NOTIFY programChanged)
    Q_PROPERTY(bool ended READ ended NOTIFY endedChanged)       // 程序已结束，只保留画面
    Q_PROPERTY(int exitCode READ exitCode NOTIFY endedChanged)
public:
    TerminalInfo(QString address, Terminals* all);
    void update(const QJsonObject& info);

    QString address() const { return address_; }
    QString name() const { return name_; }
    QString label() const { return label_; }
    QString title() const { return title_; }
    QString command() const { return command_; }
    QString cwd() const { return cwd_; }
    QString branch() const { return branch_; }
    QString project() const { return project_; }
    QString repo() const { return repo_; }
    const Status& status() const { return status_; }
    QVariantMap statusMap() const { return status_.toMap(); }
    int urgency() const { return status_.urgency; }
    bool agent() const { return agent_; }
    bool running() const { return running_; }
    QString program() const { return program_; }
    bool ended() const { return ended_; }
    int exitCode() const { return exitCode_; }
    // 其中的 agent 使用的模型，以及上下文用了多少（不知道时为 -1）。由 AgentInfo 提供给 mod
    QString model() const { return model_; }
    QString effort() const { return effort_; }
    qint64 contextUsed() const { return contextUsed_; }

    Q_INVOKABLE void close();
    Q_INVOKABLE void rename(const QString& name);  // 为空时恢复显示标题
    // 与用户粘贴相同，不会自动按回车
    Q_INVOKABLE void paste(const QString& text);
    // 替用户输入一句话并按回车，不提供给 mod。只能在 agent 停下来等用户说话时使用：它在请用户同意时，回车就是同意
    void say(const QString& text);

signals:
    void nameChanged();
    void labelChanged();
    void titleChanged();
    void commandChanged();
    void cwdChanged();
    void branchChanged();
    void projectChanged();
    void repoChanged();
    void statusChanged();
    void runningChanged();
    void programChanged();
    void endedChanged();

private:
    void updateStatus(const QJsonObject& status, const QJsonObject& notice);
    template <class T>
    void set(T& field, const T& value, void (TerminalInfo::*changed)()) {
        if (field == value) return;
        field = value;
        emit(this->*changed)();
    }

    Terminals* const all_;
    const QString address_;
    QString name_, label_, title_, command_, cwd_, branch_, project_, repo_, program_, model_, effort_;
    Status status_;
    int exitCode_ = 0;
    qint64 contextUsed_ = -1;
    bool agent_ = false, running_ = false, ended_ = false;
};

// 作为模型时按新建的顺序排列，每项的 terminal 是一个 Terminal。
// 新建终端通过工作区进行，见 Cerdr.workspaces
class Terminals : public ObjectList {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("使用 Cerdr.terminals")
    // 新终端的尺寸，由窗口设置，避免程序启动后马上重排
    Q_PROPERTY(QVariantMap newSize MEMBER newSize_ NOTIFY newSizeChanged)
public:
    Terminals(ServerLink* link, QObject* parent);
    void load();
    QVariantMap newSize() const { return newSize_; }

    // 窗口里显示一个终端的界面打开和离开。后台按窗口计算谁在看，而换 mod 时新的已经打开，旧的才离开，
    // 因此最后一个离开时 leave 才返回 true，这时才告诉后台
    void enter(const QString& address) { ++viewed_[address]; }
    bool leave(const QString& address);

    // 没有这个终端时返回空
    Q_INVOKABLE TerminalInfo* find(const QString& address) const;

signals:
    void newSizeChanged();
    void changed();  // 任何一个终端的信息有变化
    void failed(const QString& message);

private:
    friend class TerminalInfo;  // 它的操作由这里发出
    void received(const QJsonObject& m);
    TerminalInfo* put(const QJsonObject& info);
    void drop(TerminalInfo* t);
    void request(const QString& method, const QJsonObject& params);

    ServerLink* link_;
    QVariantMap newSize_;
    QHash<QString, int> viewed_;  // 正在显示的终端，各有几个界面
};
