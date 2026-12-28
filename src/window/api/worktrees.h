// git worktree：几个 agent 各用一个，不会互相改动对方的文件。在 QML 中写作 Cerdr.worktrees。
// 新建时与工作区一起，见 Workspaces::create。
#pragma once
#include <QJSValue>
#include <QJsonArray>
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
    // 一个目录所在的项目的全部 worktree，不包括主目录，然后调用 done(结果, 错误说明)。结果有 project 和 worktrees，
    // 每一项有 path、branch（没有时为空）、by（由谁新建：cerdr、claude，不知道时为空）、changes（还没有提交的改动）、
    // commits（在别处找不到的提交）、submodules（子模块里还没有推送的提交）、users（正在使用的程序，各有 name 和所在的终端 term，不在 cerdr 里时 term 为空）、locked（锁住的原因）、gone（目录已经不在）、
    // removable（可以删除）和 suggested（没有人用，删除后不会丢失内容）。有错误时结果为 null
    Q_INVOKABLE void list(const QString& folder, const QJSValue& done);
    // 删除其中的几个，然后调用 done(说明)，全部删除而且没有要说明的时为空。没有合并的分支会留下。list 的结果里
    // 有会丢失的内容时照样删除，因此要先让用户看到；结果里没有，到删除时又有了，就不删除
    Q_INVOKABLE void remove(const QVariantList& worktrees, const QJSValue& done);

    // 只供 C++ 使用：用户选中的几个，写成请求的格式
    static QJsonArray toRemove(const QVariantList& worktrees);

private:
    ServerLink* link_;
};
