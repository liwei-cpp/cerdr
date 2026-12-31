#include "agents.h"

#include <algorithm>

// 终端里的程序会报告自己的状态，或者没有终端的 mod 报告了状态
bool AgentInfo::is(const PanelInfo* panel) {
    return panel->terminal() ? panel->terminal()->agent() : !panel->report().state.isEmpty();
}

void AgentInfo::refresh() {
    PanelInfo* asking = nullptr;
    TerminalInfo* const terminal = panel_->terminal();
    for (QObject* o : workspace()->panels()->items())
        if (auto* p = static_cast<PanelInfo*>(o); !asking && terminal && !p->asks().isEmpty() && p->caller() == terminal->address())
            asking = p;
    if (terminal != terminal_) {
        terminal_ = terminal;
        emit terminalChanged();
    }
    if (asking != asking_) {
        asking_ = asking;
        emit askingChanged();
    }
    const QString model = terminal ? terminal->model() : QString(), effort = terminal ? terminal->effort() : QString();
    const qint64 used = terminal ? terminal->contextUsed() : -1;
    if (model != model_ || effort != effort_ || used != contextUsed_) {
        model_ = model;
        effort_ = effort;
        contextUsed_ = used;
        emit aboutChanged();
    }
    if (const Status& now = (asking ? asking : panel_)->now(); now != status_) {
        status_ = now;
        emit statusChanged();
    }
}

// asking 不一定需要键盘，这时键盘应当在发起的 agent 这里，而不是同一个工作区里的另一个
void AgentInfo::select() {
    workspace()->all()->goTo(workspace(), panel_);
    if (asking_) workspace()->all()->goTo(workspace(), asking_);
}

QString AgentInfo::group() const {
    static const QStringList names{"waiting", "done", "working", "idle"};
    return names[std::get<0>(rank())];
}

std::tuple<int, int, double> AgentInfo::rank() const {
    if (status_.urgency == 0) return {status_.state == "working" ? 2 : 3, 0, 0};
    return {status_.state == "done" ? 1 : 0, -status_.urgency, status_.since};
}

Agents::Agents(Workspaces* workspaces) : ObjectList("agent", workspaces), workspaces_(workspaces) {
    connect(workspaces, &Workspaces::arranged, this, &Agents::update);
}

void Agents::update() {
    QList<AgentInfo*> wanted;
    for (WorkspaceInfo* w : workspaces_->order()) wanted += w->agents();
    std::ranges::stable_sort(wanted, {}, &AgentInfo::rank);
    const QList<QObject*> before = items();
    for (QObject* a : before)
        if (!wanted.contains(a)) take(a);
    for (qsizetype i = 0; i < wanted.size(); ++i) {
        if (!items().contains(wanted[i])) append(wanted[i]);
        moveUp(items().indexOf(wanted[i]), i);
    }
}
