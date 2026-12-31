// 全部工作区里的 agent，见 docs/workspaces.md“agent 列表”。
// 哪些面板算 agent、在做什么、怎样排列只在这里决定，各个列表只负责显示。
#pragma once
#include <QPointer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include "object_list.h"
#include "status.h"
#include "workspaces.h"

// 一个 agent：报告自己在做什么的面板。由它所在的 WorkspaceInfo 建立和更新
class AgentInfo : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(Agent)
    QML_UNCREATABLE("从 Cerdr.agents 取得")
    Q_PROPERTY(PanelInfo* panel READ panel CONSTANT)  // 它所在的面板，名字是其中的 title
    Q_PROPERTY(WorkspaceInfo* workspace READ workspace CONSTANT)
    Q_PROPERTY(TerminalInfo* terminal READ terminal NOTIFY terminalChanged)  // 不在终端里的为空
    // 它请用户处理、正在等结果的面板，例如审阅。没有时为空
    Q_PROPERTY(PanelInfo* asking READ asking NOTIFY askingChanged)
    // 在做什么，各项见 status.h。在等 asking 的结果时，是等你处理
    Q_PROPERTY(QVariantMap status READ status NOTIFY statusChanged)
    // 使用的模型，例如“Opus 5.6”，以及思考强度，例如“medium”，不知道时为空；上下文用了多少（token），不知道时为 -1
    Q_PROPERTY(QString model READ model NOTIFY aboutChanged)
    Q_PROPERTY(QString effort READ effort NOTIFY aboutChanged)
    Q_PROPERTY(qint64 contextUsed READ contextUsed NOTIFY aboutChanged)
    // 列表中属于哪一组：waiting、done、working、idle
    Q_PROPERTY(QString group READ group NOTIFY statusChanged)
public:
    explicit AgentInfo(PanelInfo* panel) : QObject(panel), panel_(panel) {}
    static bool is(const PanelInfo* panel);
    void refresh();

    Q_INVOKABLE void select();  // 转到它；在等 asking 的结果时，转到那个面板

    PanelInfo* panel() const { return panel_; }
    WorkspaceInfo* workspace() const { return panel_->workspace(); }
    TerminalInfo* terminal() const { return terminal_; }
    PanelInfo* asking() const { return asking_; }
    QVariantMap status() const { return status_.toMap(); }
    QString model() const { return model_; }
    QString effort() const { return effort_; }
    qint64 contextUsed() const { return contextUsed_; }
    QString group() const;
    // 排列的次序：先看属于哪一组；等用户处理的，最紧急、等得最久的在前。其余的相同，保持原来的次序
    std::tuple<int, int, double> rank() const;

signals:
    void terminalChanged();
    void askingChanged();
    void statusChanged();
    void aboutChanged();

private:
    PanelInfo* const panel_;
    QPointer<TerminalInfo> terminal_;
    QPointer<PanelInfo> asking_;
    Status status_;
    QString model_, effort_;
    qint64 contextUsed_ = -1;
};

// 作为模型时按显示的顺序排列：等你处理、已完成、工作中、空闲。每项的 agent 是一个 Agent
class Agents : public ObjectList {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("使用 Cerdr.agents")
public:
    explicit Agents(Workspaces* workspaces);

private:
    void update();
    Workspaces* const workspaces_;
};
