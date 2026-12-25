// 所有终端及其中 agent 的状态。协议的 JSON 只在这里转换，不提供给 mod。
#pragma once
#include <QAbstractListModel>
#include <QJSValue>
#include <QJsonObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <functional>

class ServerLink;

// 一个终端。每个属性单独通知变化，界面只重新计算用到的部分
class TerminalInfo : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(Terminal)
    QML_UNCREATABLE("从 Cerdr.terminals 取得")
    Q_PROPERTY(QString address READ address CONSTANT)
    Q_PROPERTY(QString name READ name NOTIFY nameChanged)    // 用户起的名字，可能为空
    Q_PROPERTY(QString label READ label NOTIFY labelChanged)  // 用来显示的名字
    Q_PROPERTY(QString command READ command NOTIFY commandChanged)
    Q_PROPERTY(QString cwd READ cwd NOTIFY cwdChanged)
    Q_PROPERTY(QString branch READ branch NOTIFY branchChanged)
    // agent 的状态：idle、working、done、blocked、error；没有报告时为空
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    // blocked 时在等什么：permission、question、auth，或为空
    Q_PROPERTY(QString waitingFor READ waitingFor NOTIFY waitingForChanged)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)  // 状态的说明，或通知的内容
    Q_PROPERTY(int progress READ progress NOTIFY progressChanged)   // 0 到 100，-1 表示未知
    Q_PROPERTY(bool notified READ notified NOTIFY notifiedChanged)  // 有还没看到的通知
    Q_PROPERTY(double since READ since NOTIFY sinceChanged)  // 进入当前状态的时间，与 Date.now() 相同
    Q_PROPERTY(int urgency READ urgency NOTIFY urgencyChanged)  // 大于 0 表示需要用户处理，越大越紧急
    Q_PROPERTY(bool ended READ ended NOTIFY endedChanged)       // 程序已结束，只保留画面
    Q_PROPERTY(int exitCode READ exitCode NOTIFY endedChanged)
public:
    TerminalInfo(QString address, QObject* parent) : QObject(parent), address_(std::move(address)) {}
    void update(const QJsonObject& info);

    QString address() const { return address_; }
    QString name() const { return name_; }
    QString label() const { return label_; }
    QString command() const { return command_; }
    QString cwd() const { return cwd_; }
    QString branch() const { return branch_; }
    QString state() const { return state_; }
    QString waitingFor() const { return waitingFor_; }
    QString message() const { return message_; }
    int progress() const { return progress_; }
    bool notified() const { return notified_; }
    double since() const { return since_; }
    int urgency() const { return urgency_; }
    bool ended() const { return ended_; }
    int exitCode() const { return exitCode_; }

signals:
    void nameChanged();
    void labelChanged();
    void commandChanged();
    void cwdChanged();
    void branchChanged();
    void stateChanged();
    void waitingForChanged();
    void messageChanged();
    void progressChanged();
    void notifiedChanged();
    void sinceChanged();
    void urgencyChanged();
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
    QString name_, label_, command_, cwd_, branch_, state_, waitingFor_, message_;
    int progress_ = -1, urgency_ = 0, exitCode_ = 0;
    bool notified_ = false, ended_ = false;
    double since_ = 0;
};

// 作为模型时按新建的顺序排列，每项的 terminal 是一个 Terminal
class Terminals : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("使用 Cerdr.terminals")
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)  // 已经得到终端列表
    Q_PROPERTY(int count READ count NOTIFY orderChanged)
    Q_PROPERTY(TerminalInfo* current READ current NOTIFY currentChanged)  // 正在显示的，可能为空
    // 显示的顺序：需要处理的在前，其余保持新建的顺序，避免列表频繁变动
    Q_PROPERTY(QList<TerminalInfo*> order READ order NOTIFY orderChanged)
    // 需要用户处理的，最紧急、等得最久的在前
    Q_PROPERTY(QList<TerminalInfo*> waiting READ waiting NOTIFY orderChanged)
    // 新终端的尺寸，由窗口设置，避免程序启动后马上重排
    Q_PROPERTY(QVariantMap newSize MEMBER newSize_ NOTIFY newSizeChanged)
public:
    Terminals(ServerLink* link, QObject* parent);

    bool ready() const { return ready_; }
    int count() const { return int(all_.size()); }
    TerminalInfo* current() const { return current_; }
    QList<TerminalInfo*> order() const { return order_; }
    QList<TerminalInfo*> waiting() const { return waiting_; }

    Q_INVOKABLE void select(TerminalInfo* t);
    Q_INVOKABLE void selectNext(int step);
    Q_INVOKABLE void selectWaiting();
    // what：command（为空时打开 shell）、cwd、name。完成后调用 done(错误说明)，成功时为空
    Q_INVOKABLE void create(const QVariantMap& what, const QJSValue& done = {});
    Q_INVOKABLE void close(TerminalInfo* t);
    Q_INVOKABLE void rename(TerminalInfo* t, const QString& name);
    Q_INVOKABLE void restart(TerminalInfo* t);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void readyChanged();
    void currentChanged();
    void orderChanged();
    void newSizeChanged();
    void failed(const QString& message);  // 某个操作没有成功

private:
    void load();
    void received(const QJsonObject& m);
    TerminalInfo* find(const QString& address) const;
    TerminalInfo* put(const QJsonObject& info);
    void drop(TerminalInfo* t);
    void setCurrent(TerminalInfo* t);
    void sort();
    void start(const QVariantMap& what, std::function<void(const QString& error)> done);
    void request(const QString& method, const QJsonObject& params);

    ServerLink* link_;
    QList<TerminalInfo*> all_, order_, waiting_;
    TerminalInfo* current_ = nullptr;
    QVariantMap newSize_;
    bool ready_ = false;
};
