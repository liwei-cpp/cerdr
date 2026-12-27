// git worktree：几个 agent 各用一个，不会互相改动对方的文件。在 QML 中写作 Cerdr.worktrees。
// 新建时与工作区一起，见 Workspaces::create。
#pragma once
#include <QJSValue>
#include <QObject>
#include <QtQml/qqmlregistration.h>

class ServerLink;

class Worktrees : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("使用 Cerdr.worktrees")
public:
    Worktrees(ServerLink* link, QObject* parent) : QObject(parent), link_(link) {}

    // 查看本机的一个目录，然后调用 done(结果)：repo 是所在的工作目录，不在 git 仓库中时为空；
    // 还有 branch、project 和 changes（还没有提交的改动有几处）。不能查看时结果为 null
    Q_INVOKABLE void look(const QString& folder, const QJSValue& done);

private:
    ServerLink* link_;
};
