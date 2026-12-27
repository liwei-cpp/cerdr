// 每个 mod 的界面都以 Panel 为根元素。它是 mod 与 cerdr 之间的联系。
#pragma once
#include <QJSValue>
#include <QPointer>
#include <QQuickItem>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include "workspaces.h"

class Panel : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    // 打开时传入的内容，创建时已经就绪，之后可能变化；没有时为空对象
    Q_PROPERTY(QVariantMap input READ input NOTIFY inputChanged)
    // 所属的工作区。整个窗口共用的面板为空，应使用 Cerdr.workspaces.current
    Q_PROPERTY(WorkspaceInfo* workspace READ workspace CONSTANT)
    // 标题栏所属的面板，只用于提供 panel.bar 的 mod，其它的为空
    Q_PROPERTY(PanelInfo* target READ target CONSTANT)
    // 得到键盘焦点时由哪个元素接收输入。不设置表示不需要键盘
    Q_PROPERTY(QQuickItem* focusItem MEMBER focusItem_ NOTIFY focusItemChanged)
    // 显示在列表等处的名称，不设置时使用 mod 的名称
    Q_PROPERTY(QString title MEMBER title_ NOTIFY titleChanged)
    // 现在关闭会丢失内容，因此先询问用户。dirtyReason 说明会丢失什么，显示在询问中，例如“有 2 条意见还没有提交”
    Q_PROPERTY(bool dirty MEMBER dirty_ NOTIFY dirtyChanged)
    Q_PROPERTY(QString dirtyReason MEMBER dirtyReason_ NOTIFY dirtyReasonChanged)
    // 正在做什么，例如 ({ state: "working", text: "正在测试", progress: 40 })，显示在列表等处。
    // state 是 idle、working、blocked（等用户处理）、done（用户看到以后变为 idle）或 error。
    // 不叫 state：每个 Qt Quick 元素已经有这个属性。终端的状态由后台得到，不用报告
    Q_PROPERTY(QVariantMap status MEMBER status_ NOTIFY statusChanged)
    // agent 或脚本在等这个面板的结果时，是这次调用的编号，完成时应调用 complete；没有人在等时为空。
    // 面板已经打开时可能接到新的调用，内容也许已经变化，应在 onCallChanged 中重新读取
    Q_PROPERTY(QString call READ call NOTIFY callChanged)
    // 可以保存为 JSON 的状态。重新打开窗口或 mod 更新后交还。修改时要整个重新赋值
    Q_PROPERTY(QVariant savedState READ savedState WRITE setSavedState NOTIFY savedStateChanged)
public:
    explicit Panel(QQuickItem* parent = nullptr) : QQuickItem(parent) { setFlag(ItemIsFocusScope); }

    // 关闭面板，不再询问用户
    Q_INVOKABLE void close() { emit closeRequested(); }
    // 工作完成，关闭面板。output 按功能定义中的 output 填写，交给正在等待的一方
    Q_INVOKABLE void complete(const QVariantMap& output = {}) { emit completeRequested(output); }
    // 无法完成，把原因告诉正在等待的一方。没有人在等时不起作用
    Q_INVOKABLE void fail(const QString& message) { emit failRequested(message); }
    // 在工作区所在的机器上运行命令。what 中是 argv（程序和参数）、cwd（默认为工作区的目录）、
    // timeout（毫秒，默认 30 秒）。结束后调用 done，参数中是 code、out、err、truncated；
    // 无法运行时 error 是原因，否则为空。面板关闭后不再调用
    Q_INVOKABLE void exec(const QVariantMap& what, const QJSValue& done);
    // 重新运行面板中已经结束的终端
    Q_INVOKABLE void restart() { emit restartRequested(); }

    QString mod;  // 由哪个 mod 显示，只供 C++ 使用

    QVariantMap input() const { return input_; }
    void setInput(const QVariantMap& v) {
        if (v == input_) return;
        input_ = v;
        emit inputChanged();
    }
    WorkspaceInfo* workspace() const { return workspace_; }
    void setWorkspace(WorkspaceInfo* w) { workspace_ = w; }
    PanelInfo* target() const { return target_; }
    void setTarget(PanelInfo* t) { target_ = t; }
    QQuickItem* focusItem() const { return focusItem_; }
    QString title() const { return title_; }
    bool dirty() const { return dirty_; }
    QVariantMap status() const { return status_; }
    QString call() const { return call_; }
    void setCall(const QString& c) {
        if (c == call_) return;
        call_ = c;
        emit callChanged();
    }
    QVariant savedState() const { return savedState_; }
    void setSavedState(const QVariant& v) {
        const QVariant plain = v.canConvert<QJSValue>() ? v.value<QJSValue>().toVariant() : v;
        if (plain == savedState_) return;
        savedState_ = plain;
        emit savedStateChanged();
    }

signals:
    // 用户按了“同意”的快捷键。只发给正在请用户确认（edit.confirm）的面板，与点击其中的“同意”按钮相同
    void agreed();
    void inputChanged();
    void focusItemChanged();
    void titleChanged();
    void dirtyChanged();
    void dirtyReasonChanged();
    void statusChanged();
    void callChanged();
    void savedStateChanged();
    void closeRequested();
    void completeRequested(const QVariantMap& output);
    void failRequested(const QString& message);
    void restartRequested();

private:
    QVariantMap input_;
    QPointer<WorkspaceInfo> workspace_;
    QPointer<PanelInfo> target_;
    QPointer<QQuickItem> focusItem_;
    QString title_;
    bool dirty_ = false;
    QString dirtyReason_;
    QVariantMap status_;
    QString call_;
    QVariant savedState_;
};
