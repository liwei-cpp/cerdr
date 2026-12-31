// 每个 mod 的界面都以 Panel 为根元素。它是 mod 与 cerdr 之间的联系。
#pragma once
#include <QColor>
#include <QJSValue>
#include <QJsonObject>
#include <QPointer>
#include <QQuickItem>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <optional>

#include "file_watch.h"
#include "language_servers.h"
#include "server_link.h"
#include "workspaces.h"

class Panel : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    // 打开时传入的内容，创建时已经就绪，之后可能变化；没有时为空对象
    Q_PROPERTY(QVariantMap input READ input NOTIFY inputChanged)
    // mod.json 中 options 的每一项现在的值，由 mod、layout 和用户决定。创建时已经就绪，改变时不重新加载。
    // 类型是 path 的可以直接用作图片的 source，没有时为空
    Q_PROPERTY(QVariantMap options READ options NOTIFY optionsChanged)
    // 正在做哪个功能，用户直接打开 mod 时为空。提供几个功能的 mod 用它区分，再次打开时可能变化
    Q_PROPERTY(QString function READ function NOTIFY functionChanged)
    // 第几次被要求打开。再次打开时加一，即使 input 没有变化；重新打开窗口时不变。
    // 把处理过的记在 savedState 中，就能知道有没有还没处理的，例如窗口关着时 agent 要求打开的
    Q_PROPERTY(int requests READ requests NOTIFY requestsChanged)
    // 所属的工作区。整个窗口共用的面板为空，应使用 Cerdr.workspaces.current
    Q_PROPERTY(WorkspaceInfo* workspace READ workspace CONSTANT)
    // 标题栏所属的面板，只用于提供 panel.bar 的 mod，其它的为空
    Q_PROPERTY(PanelInfo* target READ target CONSTANT)
    // 得到键盘焦点时由哪个元素接收输入。不设置表示不需要键盘
    Q_PROPERTY(QQuickItem* focusItem MEMBER focusItem_ NOTIFY focusItemChanged)
    // 显示在列表等处的名称，不设置时使用 mod 的名称
    Q_PROPERTY(QString title MEMBER title_ NOTIFY titleChanged)
    // 显示在标题前面的图标，不设置时没有。相对的路径从 mod 的目录算起
    Q_PROPERTY(QUrl icon MEMBER icon_ NOTIFY iconChanged)
    // 里面打开的文件（绝对路径），没有时为空。标题栏上可以复制它，或者打开它所在的位置
    Q_PROPERTY(QString file MEMBER file_ NOTIFY fileOpened)
    // 现在能用的快捷键，由提供 help.show 的 mod 列出，例如 [{ keys: "F12", text: "转到定义" }]。
    // 几个键做相近的事时，keys 是一组。只用来显示，按键仍由 mod 自己处理
    Q_PROPERTY(QVariantList shortcuts MEMBER shortcuts_ NOTIFY shortcutsChanged)
    // 底色，由 cerdr 画，可以是透明的。不设置时是 Cerdr.theme.background
    Q_PROPERTY(QColor background MEMBER background_ NOTIFY backgroundChanged)
    // 现在关闭会丢失内容，因此先询问用户。dirtyReason 说明会丢失什么，显示在询问中，例如“有 2 条意见还没有提交”
    Q_PROPERTY(bool dirty MEMBER dirty_ NOTIFY dirtyChanged)
    Q_PROPERTY(QString dirtyReason MEMBER dirtyReason_ NOTIFY dirtyReasonChanged)
    // 正在做什么，例如 ({ state: "working", text: "正在测试", progress: 40 })，显示在列表等处。
    // 各项和可以用的 state 见 status.h。显示终端的 mod 把终端的 status 交给它。
    // 从来没有设置过时有默认值：面板中的终端（input.term）的状态，没有终端时为空。
    // 不叫 state：每个 Qt Quick 元素已经有这个属性
    Q_PROPERTY(QVariantMap status READ status WRITE setStatus NOTIFY statusChanged)
    // agent 或脚本在等这个面板的结果时，是这次调用的编号，完成时应调用 complete；没有人在等时为空。
    // 面板已经打开时可能接到新的调用，内容也许已经变化，应在 onCallChanged 中重新读取
    Q_PROPERTY(QString call READ call NOTIFY callChanged)
    // 里面还有调用以外的内容，例如用户自己打开的文件，因此调用结束或者取消以后面板留着
    Q_PROPERTY(bool keepOpen MEMBER keepOpen_ NOTIFY keepOpenChanged)
    // 要留意的文件（绝对路径）。面板看得见时，其中的文件有变化就发出 fileChanged，最多晚一秒
    Q_PROPERTY(QStringList watchedFiles READ watchedFiles WRITE setWatchedFiles NOTIFY watchedFilesChanged)
    // 可以保存为 JSON 的状态。重新打开窗口或 mod 更新后交还。修改时要整个重新赋值
    Q_PROPERTY(QVariant savedState READ savedState WRITE setSavedState NOTIFY savedStateChanged)
public:
    explicit Panel(QQuickItem* parent = nullptr) : QQuickItem(parent) { setFlag(ItemIsFocusScope); }

    // 关闭面板，不再询问用户
    Q_INVOKABLE void close() { emit closeRequested(); }
    // 与 Cerdr.call 相同，但是打开的临时界面盖在这一个的上面，关掉以后回到这里。只用于 scope 是 window 的临时界面
    Q_INVOKABLE void openAbove(const QString& function, const QVariantMap& input = {}) { emit aboveRequested(function, input); }
    // 工作完成，关闭面板（keepOpen 时留着）。output 按功能定义中的 output 填写，交给正在等待的一方
    Q_INVOKABLE void complete(const QVariantMap& output = {}) { emit completeRequested(output); }
    // 无法完成，把原因告诉正在等待的一方。没有人在等时不起作用
    Q_INVOKABLE void fail(const QString& message) { emit failRequested(message); }
    // 在工作区所在的机器上运行命令。what 中是 argv（程序和参数）、cwd（默认为工作区的目录）、
    // timeout（毫秒，默认 30 秒）。结束后调用 done，参数中是 code、out、err、truncated；
    // 无法运行时 error 是原因，否则为空。面板关闭后不再调用
    Q_INVOKABLE void exec(const QVariantMap& what, const QJSValue& done);
    // 读取工作区所在的机器上的一个文本文件（UTF-8，最多 5 MB），path 是绝对路径。结束后调用 done，参数中是 text、
    // version（内容的版本，保存时交回）、writable；不能读取时 error 是原因，code 是种类，例如 no_file、not_text、too_big
    Q_INVOKABLE void readFile(const QString& path, const QJSValue& done);
    // 工作区所在的机器上的一个文件或目录的网址，用作图片的 source，或者交给 WebPage 中的网页。目录以 / 结尾，
    // 其中的文件可以写相对的路径。这台机器上的文件现在不能显示时为空
    Q_INVOKABLE QUrl fileUrl(const QString& path) const;
    // 保存，what 中是 path、text 和 version（读取或上次保存时得到的，新建时为空）。结束后调用 done，参数中是新的 version。
    // 内容已经不是那个版本时不写入，这时 code 是 changed；文件已经不在时是 gone
    Q_INVOKABLE void writeFile(const QVariantMap& what, const QJSValue& done);
    // 删除，what 中是 path 和 version，其余与 writeFile 相同。本来就没有这个文件时 version 为空，也算成功。
    // 在 ownFolder 中时，因此空了的目录一起删除
    Q_INVOKABLE void removeFile(const QVariantMap& what, const QJSValue& done);
    // 剪贴板里是图片时（Cerdr.clipboardImage）存到 folder 中，没有这个目录时建立。文件名按时间取，不覆盖。
    // 结束后调用 done，参数中是 paths。不是图片时什么也不做，返回 false，这时应当照常粘贴文字
    Q_INVOKABLE bool pasteImage(const QString& folder, const QJSValue& done);
    // 这个 mod 存放自己的文件的目录，不在用户的项目里面。每个 worktree 一个，不在 git 仓库中的，每个目录一个；
    // workspace.folder 变化以后要重新取得。结束后调用 done，参数中是 folder。它可能还不存在，writeFile 会建立
    Q_INVOKABLE void ownFolder(const QJSValue& done);
    // 为一个文件启动语言服务器（Cerdr.language 说明的那一个），在工作区所在的机器上运行。结束后调用 done，参数中是
    // server（编号）和 root（项目的目录，没有时为空）；同一个项目的同一种语言只启动一份，编号相同。不能启动时 code 是
    // not_installed（没有安装）、not_built（项目还没有编译过，不能检查）等。面板关闭时自动结束
    Q_INVOKABLE void startLanguage(const QString& path, const QJSValue& done);
    // 向它发送一条消息（LSP 的 JSON，不包括前面的长度），以及结束它。它的消息由 languageSaid 交来
    Q_INVOKABLE void tellLanguage(const QString& server, const QString& message);
    Q_INVOKABLE void stopLanguage(const QString& server);
    // 从一组中固定选一项，例如为每个面板选一个头像，见 PanelInfo::pick。标题栏和效果选的与所在的面板相同
    Q_INVOKABLE QVariant pick(const QVariantList& from) const { return info_ ? info_->pick(from) : QVariant(); }
    // 重新运行面板中已经结束的终端
    Q_INVOKABLE void restart() { emit restartRequested(); }

    QString mod;  // 由哪个 mod 显示，只供 C++ 使用

    QVariantMap options() const { return options_; }
    void setOptions(const QVariantMap& v) {
        if (v == options_) return;
        options_ = v;
        emit optionsChanged();
    }
    QVariantMap input() const { return input_; }
    void setInput(const QVariantMap& v) {
        if (v == input_) return;
        input_ = v;
        emit inputChanged();
    }
    QString function() const { return function_; }
    void setFunction(const QString& f) {
        if (f == function_) return;
        function_ = f;
        emit functionChanged();
    }
    int requests() const { return requests_; }
    void setRequests(int n) {
        if (n == requests_) return;
        requests_ = n;
        emit requestsChanged();
    }
    WorkspaceInfo* workspace() const { return workspace_; }
    void setWorkspace(WorkspaceInfo* w) { workspace_ = w; }
    PanelInfo* target() const { return target_; }
    void setInfo(PanelInfo* i) {
        target_ = i->target();
        info_ = target_ ? target_.data() : i;
    }
    QQuickItem* focusItem() const { return focusItem_; }
    QString title() const { return title_; }
    QUrl icon() const { return icon_; }
    QString file() const { return file_; }
    QVariantList shortcuts() const { return shortcuts_; }
    bool dirty() const { return dirty_; }
    QVariantMap status() const;
    void setStatus(const QVariantMap& s);
    bool keepOpen() const { return keepOpen_; }
    QString call() const { return call_; }
    void setCall(const QString& c) {
        if (c == call_) return;
        call_ = c;
        emit callChanged();
    }
    QStringList watchedFiles() const { return watch_ ? watch_->paths() : QStringList(); }
    void setWatchedFiles(const QStringList& paths);
    // 向工作区所在的机器发出请求
    void request(const QString& method, QJsonObject params, ServerLink::Callback done);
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
    // 就要关闭，或者窗口就要退出。可以最后保存一次，但收不到结果；关闭前要询问用户的用 dirty
    void leaving();
    // watchedFiles 中的这个文件可能变了，或者已经不在了。开始留意时每个也通知一次。重新读取，再比较版本
    void fileChanged(const QString& path);
    void watchedFilesChanged();
    // 语言服务器发来的消息，按次序，每条是 JSON
    void languageSaid(const QString& server, const QStringList& messages);
    // 语言服务器自己结束了，reason 是原因。为空时是与它断开了，例如后台程序重新启动过，可以再次启动。
    // 用 stopLanguage 结束的不通知
    void languageEnded(const QString& server, const QString& reason);
    void inputChanged();
    void optionsChanged();
    void functionChanged();
    void requestsChanged();
    void focusItemChanged();
    void titleChanged();
    void iconChanged();
    void fileOpened();  // 不叫 fileChanged，那是文件的内容变了
    void shortcutsChanged();
    void backgroundChanged();
    void dirtyChanged();
    void dirtyReasonChanged();
    void statusChanged();
    void callChanged();
    void keepOpenChanged();
    void savedStateChanged();
    void closeRequested();
    void aboveRequested(const QString& function, const QVariantMap& input);
    void completeRequested(const QVariantMap& output);
    void failRequested(const QString& message);
    void restartRequested();

private:
    void componentComplete() override;
    void followTerminal();
    // 与 request 相同，结果交给 mod。面板关闭后不再调用
    void ask(const QString& method, QJsonObject params, const QJSValue& done);
    ServerLink::Callback answer(const QJSValue& done);
    // 不用请求就知道不行。与成功时一样，稍后才调用 done
    void refuse(const QJSValue& done, const QString& problem);
    bool isLocal() const;  // 工作区在这台机器上

    QVariantMap input_, options_;
    QString function_;
    int requests_ = 0;
    QPointer<WorkspaceInfo> workspace_;
    QPointer<PanelInfo> target_, info_;
    QPointer<QQuickItem> focusItem_;
    QString title_;
    QUrl icon_;
    QString file_;
    QVariantList shortcuts_;
    QColor background_;  // 没有设置时无效
    bool dirty_ = false;
    QString dirtyReason_;
    std::optional<QVariantMap> status_;  // 没有设置过时为空
    QPointer<TerminalInfo> terminal_;    // 由它得到默认的状态
    QString call_;
    bool keepOpen_ = false;
    FileWatch* watch_ = nullptr;
    LanguageServers* languages_ = nullptr;
    QVariant savedState_;
};
