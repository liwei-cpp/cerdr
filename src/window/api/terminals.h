// 所有终端及其中 agent 的状态。协议的 JSON 只在这里转换，不提供给 mod。
#pragma once
#include <QJsonObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include "object_list.h"

class ServerLink;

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
    // agent 的状态：idle、working、done、blocked、error、interrupted（重启前没有做完）；没有报告时为空
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    // blocked 时在等什么：permission、question、auth，或为空
    Q_PROPERTY(QString waitingFor READ waitingFor NOTIFY waitingForChanged)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)  // 状态的说明，或通知的内容
    Q_PROPERTY(int progress READ progress NOTIFY progressChanged)   // 0 到 100，-1 表示未知
    Q_PROPERTY(bool notified READ notified NOTIFY notifiedChanged)  // 有还没看到的通知
    Q_PROPERTY(double since READ since NOTIFY sinceChanged)  // 进入当前状态的时间，与 Date.now() 相同
    Q_PROPERTY(int urgency READ urgency NOTIFY urgencyChanged)  // 大于 0 表示需要用户处理，越大越紧急
    // 前台有没有程序在运行，以及它的名称；停在命令提示符时没有
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(QString program READ program NOTIFY programChanged)
    Q_PROPERTY(bool ended READ ended NOTIFY endedChanged)       // 程序已结束，只保留画面
    Q_PROPERTY(int exitCode READ exitCode NOTIFY endedChanged)
public:
    static constexpr int kBlocked = 4;  // agent 在等用户时的 urgency

    TerminalInfo(QString address, QObject* parent) : QObject(parent), address_(std::move(address)) {}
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
    QString state() const { return state_; }
    QString waitingFor() const { return waitingFor_; }
    QString message() const { return message_; }
    int progress() const { return progress_; }
    bool notified() const { return notified_; }
    double since() const { return since_; }
    int urgency() const { return urgency_; }
    bool running() const { return running_; }
    QString program() const { return program_; }
    bool ended() const { return ended_; }
    int exitCode() const { return exitCode_; }

signals:
    void nameChanged();
    void labelChanged();
    void titleChanged();
    void commandChanged();
    void cwdChanged();
    void branchChanged();
    void projectChanged();
    void repoChanged();
    void stateChanged();
    void waitingForChanged();
    void messageChanged();
    void progressChanged();
    void notifiedChanged();
    void sinceChanged();
    void urgencyChanged();
    void runningChanged();
    void programChanged();
    void endedChanged();

private:
    template <class T>
    bool set(T& field, const T& value, void (TerminalInfo::*changed)()) {
        if (field == value) return false;
        field = value;
        emit(this->*changed)();
        return true;
    }

    const QString address_;
    QString name_, label_, title_, command_, cwd_, branch_, project_, repo_, state_, waitingFor_, message_, program_;
    int progress_ = -1, urgency_ = 0, exitCode_ = 0;
    bool notified_ = false, running_ = false, ended_ = false;
    double since_ = 0;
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

    // 没有这个终端时返回空
    Q_INVOKABLE TerminalInfo* find(const QString& address) const;
    Q_INVOKABLE void close(TerminalInfo* t);
    Q_INVOKABLE void rename(TerminalInfo* t, const QString& name);
    // 与用户粘贴相同，不会自动按回车
    Q_INVOKABLE void paste(TerminalInfo* t, const QString& text);

signals:
    void newSizeChanged();
    void changed();  // 任何一个终端的信息有变化
    void failed(const QString& message);

private:
    void received(const QJsonObject& m);
    TerminalInfo* put(const QJsonObject& info);
    void drop(TerminalInfo* t);
    void request(const QString& method, const QJsonObject& params);

    ServerLink* link_;
    QVariantMap newSize_;
};
