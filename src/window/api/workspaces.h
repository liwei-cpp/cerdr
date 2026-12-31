// 工作区。内容由 server 保存，这里转换为 QML 可以使用的对象。
#pragma once
#include <QJSValue>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QPointer>
#include <QSizeF>
#include <QVariantMap>
#include <functional>

#include "object_list.h"
#include "terminals.h"

class AgentInfo;
class ServerLink;
class WorkspaceInfo;
class Workspaces;

// 一个面板的位置和内容。由窗口框架使用；标题栏通过 Panel.target 使用，其它 mod 使用的是 Panel
class PanelInfo : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("由 cerdr 建立")
    Q_PROPERTY(QString id READ id CONSTANT)
    Q_PROPERTY(QVariantMap input READ input NOTIFY inputChanged)
    Q_PROPERTY(WorkspaceInfo* workspace READ workspace CONSTANT)
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(QUrl icon READ icon NOTIFY iconChanged)  // 显示在标题前面，由 mod 决定，没有时为空
    // 里面打开的文件，由 mod 说明，没有时为空。供标题栏使用：copyFile 复制它的完整路径，showFile 在文件管理器中显示它
    Q_PROPERTY(QString file READ file NOTIFY fileChanged)
    Q_PROPERTY(QVariantList shortcuts READ shortcuts NOTIFY shortcutsChanged)  // 现在能用的快捷键，由 mod 说明，见 Panel
    // 有调用在等这个面板的结果时，是请用户做的事；没有时为空
    Q_PROPERTY(QString asks READ asks NOTIFY asksChanged)
    Q_PROPERTY(QString function READ function NOTIFY modChanged)  // 直接打开的 mod 为空
    Q_PROPERTY(QString mod READ mod NOTIFY modChanged)
    Q_PROPERTY(bool confirms READ confirms NOTIFY modChanged)  // agent 准备修改文件，请用户确认。不是用户打开的
    Q_PROPERTY(bool titled READ titled NOTIFY titledChanged)  // 上方有标题栏
    Q_PROPERTY(bool switchable READ switchable NOTIFY modChanged)  // 可以换用能做同一件事的另一个 mod
    // 与它在同一个位置、一次只显示一个的面板，包括它自己；没有排成标签页时为空
    Q_PROPERTY(QList<PanelInfo*> tabs READ tabs NOTIFY tabsChanged)
    // 看不到：在标签页的后面，或者被占满工作区的面板挡住。用 show() 显示
    Q_PROPERTY(bool hidden READ hidden NOTIFY hiddenChanged)
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)  // 用户正在使用的
    // 其中的 mod 或终端在做什么，各项见 status.h
    Q_PROPERTY(QVariantMap status READ status NOTIFY statusChanged)
    Q_PROPERTY(int urgency READ urgency NOTIFY statusChanged)  // 大于 0 表示需要用户处理，越大越紧急
    // 没有放大时的大小，由窗口框架填写，打开新的面板时告诉后台
    Q_PROPERTY(QSizeF size MEMBER size NOTIFY sizeChanged)
    // 暂时占满整个工作区。同时只有一个；打开新的面板时还原
    Q_PROPERTY(bool maximized READ maximized WRITE setMaximized NOTIFY maximizedChanged)
public:
    // target 是标题栏所属的面板
    PanelInfo(const QJsonObject& info, WorkspaceInfo* workspace, QObject* parent, PanelInfo* target = nullptr);
    void update(const QJsonObject& info);
    void setMod(const QString& mod, const QVariant& saved = {});  // saved 是它以前保存的内容

    QString id() const { return id_; }  // 整个窗口共用的面板没有编号
    QString function() const { return function_; }
    QString mod() const { return mod_; }
    QVariantMap input() const { return input_; }
    int requests() const { return requests_; }
    WorkspaceInfo* workspace() const { return workspace_; }
    QString asks() const { return asks_; }
    QString call() const { return call_; }
    QString caller() const { return caller_; }  // 发起 call 的终端
    TerminalInfo* terminal() const { return terminal_; }  // 其中的终端，没有时为空
    bool titled() const { return titled_; }
    bool switchable() const { return switchable_; }  // 打开能做同一件事的 mod 时，由它代替
    bool confirms() const { return confirms_; }
    // 请用户做的事刚刚出现，用户还来不及看清
    Q_INVOKABLE bool justAsked() const { return !asked_.isValid() || asked_.elapsed() < 400; }
    // 供标题栏使用。有未完成的工作时，前两项先由窗口请用户确认
    Q_INVOKABLE void close();
    Q_INVOKABLE void use(const QString& mod);  // 换用另一个 mod 显示
    Q_INVOKABLE void show();                   // 使它显示出来并转到它
    Q_INVOKABLE void copyFile();
    Q_INVOKABLE void showFile();
    // 从一组中固定选一项，例如选一个头像。同一个面板总是选同一个位置上的，重启以后也是
    Q_INVOKABLE QVariant pick(const QVariantList& from) const;
    PanelInfo* target() const { return target_; }
    bool maximized() const { return maximized_; }
    void setMaximized(bool on);
    QList<PanelInfo*> tabs() const { return tabs_; }
    bool hidden() const { return hidden_; }
    Q_INVOKABLE void reveal();  // 被挡住时使它显示出来
    bool active() const { return active_; }
    void setActive(bool on);
    QVariantMap status() const { return status_.toMap(); }
    int urgency() const { return status_.urgency; }
    const Status& now() const { return status_; }
    const Status& report() const { return report_; }  // mod 报告的
    // 以下由窗口框架告诉它，由此得出状态
    void setReport(const QVariantMap& status);    // mod 报告的，没有时为空
    void setUnusable(const QString& reason);      // 没有能用的 mod，能用时为空
    void setSeen(bool on);                        // 用户现在看得到它
    QString title() const { return title_; }
    void setTitle(const QString& t) {
        if (t == title_) return;
        title_ = t;
        emit titleChanged();
    }
    QUrl icon() const { return icon_; }
    void setIcon(const QUrl& icon) {
        if (icon == icon_) return;
        icon_ = icon;
        emit iconChanged();
    }
    QString file() const { return file_; }
    QVariantList shortcuts() const { return shortcuts_; }
    void setShortcuts(const QVariantList& list) {
        if (list == shortcuts_) return;
        shortcuts_ = list;
        emit shortcutsChanged();
    }
    void setFile(const QString& file) {
        if (file == file_) return;
        file_ = file;
        emit fileChanged();
    }
    QVariant state;  // mod 要求保存的内容
    bool keeps = false;  // 后台知道的 Panel::keepOpen
    QSizeF size;

signals:
    void inputChanged();
    void requestsChanged();
    void modChanged();
    void titleChanged();
    void iconChanged();
    void shortcutsChanged();
    void fileChanged();
    void asksChanged();
    void callChanged();
    void titledChanged();
    void maximizedChanged();
    void tabsChanged();
    void hiddenChanged();
    void activeChanged();
    void statusChanged();
    void reported();  // 状态要重新计算
    void sizeChanged();

private:
    friend class WorkspaceInfo;  // 由它根据全部面板计算以下几项
    void bringToFront();
    void refresh();
    void changed();
    QList<PanelInfo*> tabs_;
    QElapsedTimer asked_;
    int front_ = 0;  // 标签页中显示最大的那个，即最近使用的
    bool hidden_ = false, active_ = false, seen_ = false;
    Status status_, report_;
    QString unusable_, reason_;  // reason_ 是进入现在的状态的原因，它变化时重新计时

    WorkspaceInfo* const workspace_;
    PanelInfo* const target_;
    QString title_;  // 由 mod 决定，没有时为 mod 的名称
    QUrl icon_;
    QString file_;
    QVariantList shortcuts_;
    QString id_, function_, mod_, asks_, call_, caller_;
    QPointer<TerminalInfo> terminal_;
    bool titled_ = false, switchable_ = false, maximized_ = false, confirms_ = false;
    QVariantMap input_;
    int requests_ = 0;
};

class WorkspaceInfo : public QObject {
    Q_OBJECT
    Q_MOC_INCLUDE("agents.h")
    QML_NAMED_ELEMENT(Workspace)
    QML_UNCREATABLE("从 Cerdr.workspaces 取得")
    Q_PROPERTY(QString id READ id CONSTANT)
    Q_PROPERTY(QString name READ name NOTIFY nameChanged)      // 用户起的名字，可能为空
    // 用来显示的名字：用户起的、分支名或者目录名，同一个项目中不会重复
    Q_PROPERTY(QString label READ label NOTIFY labelChanged)
    // 所属项目的名字，同名的项目加上所在的目录；fullLabel 是它加上 label，用在没有写明项目的地方
    Q_PROPERTY(QString projectLabel READ projectLabel NOTIFY labelChanged)
    Q_PROPERTY(QString fullLabel READ fullLabel NOTIFY labelChanged)
    Q_PROPERTY(QString folder READ folder NOTIFY folderChanged)
    Q_PROPERTY(QString branch READ branch NOTIFY branchChanged)
    // 所属的项目，见 Terminal。路径相同但机器不同的，不是同一个项目
    Q_PROPERTY(QString project READ project NOTIFY projectChanged)
    Q_PROPERTY(QString machine READ machine NOTIFY projectChanged)
    // 其中最需要用户处理的面板的状态，都不需要时是正在运行的那个
    Q_PROPERTY(QVariantMap status READ status NOTIFY statusChanged)
    Q_PROPERTY(int urgency READ urgency NOTIFY urgencyChanged)  // 大于 0 表示需要用户处理，越大越紧急
    // agent 通过功能请用户做的事，例如“审阅代码改动”，没有时为空
    Q_PROPERTY(QString asks READ asks NOTIFY asksChanged)
    // 其中的终端，可能没有。terminal 是最需要用户处理的那个
    Q_PROPERTY(TerminalInfo* terminal READ terminal NOTIFY terminalChanged)
    Q_PROPERTY(QList<TerminalInfo*> terminals READ terminals NOTIFY terminalsChanged)
    Q_PROPERTY(QList<AgentInfo*> agents READ agents NOTIFY agentsChanged)  // 其中的 agent，见 Cerdr.agents
    Q_PROPERTY(ObjectList* panels READ panels CONSTANT)
    Q_PROPERTY(QJsonObject tree READ tree NOTIFY treeChanged)  // panels 怎样摆放，供窗口框架使用
    Q_PROPERTY(bool adjusted READ adjusted NOTIFY adjustedChanged)  // 用户调整过面板的摆放
    // 用户打开的 mod
    Q_PROPERTY(QStringList openMods READ openMods NOTIFY openModsChanged)
public:
    WorkspaceInfo(QString id, Workspaces* all);
    Workspaces* all() const { return all_; }
    void update(const QJsonObject& info);
    void refresh(const Terminals& all);  // 终端有变化时重新计算
    void updateHidden();                 // 标签页的次序或放大的面板有变化时
    PanelInfo* urgentPanel() const;      // 最需要用户处理的，没有时为空

    Q_INVOKABLE void select();  // 切换到它
    Q_INVOKABLE void close();   // 其中有未完成的工作时，先由窗口请用户确认
    Q_INVOKABLE void rename(const QString& name);

    QString id() const { return id_; }
    QString name() const { return name_; }
    QString label() const { return label_; }
    QString projectLabel() const { return projectLabel_; }
    QString fullLabel() const;
    void setLabels(const QString& label, const QString& project);
    QString ownLabel() const;  // 还没有与其它工作区区分的名字
    QString folder() const { return folder_; }
    QString branch() const { return branch_; }
    QString project() const { return project_; }
    QString machine() const { return machine_; }
    QVariantMap status() const { return status_.toMap(); }
    int urgency() const { return status_.urgency; }
    double since() const { return status_.since; }
    QString asks() const { return asks_; }
    TerminalInfo* terminal() const { return terminal_; }
    QList<TerminalInfo*> terminals() const { return terminals_; }
    QList<AgentInfo*> agents() const { return agents_; }
    ObjectList* panels() { return &panels_; }
    QJsonObject tree() const { return tree_; }
    bool adjusted() const { return adjusted_; }
    QStringList openMods() const { return openMods_; }
    bool usedWorktrees() const { return usedWorktrees_; }
    QString repo() const { return terminals_.isEmpty() ? lastRepo_ : terminals_.constFirst()->repo(); }

signals:
    void nameChanged();
    void labelChanged();
    void folderChanged();
    void branchChanged();
    void projectChanged();
    void statusChanged();
    void urgencyChanged();
    void reported();  // 其中面板的状态要重新计算
    void asksChanged();
    void terminalChanged();
    void terminalsChanged();
    void agentsChanged();
    void openModsChanged();
    void treeChanged();
    void adjustedChanged();

private:
    PanelInfo* panel(const QString& id) const;
    void updateTabs();

    Workspaces* const all_;
    const QString id_;
    QJsonObject tree_;
    QString name_, label_, projectLabel_, folder_, branch_, project_, machine_;
    QString lastFolder_, lastProject_, lastRepo_;  // 没有终端时使用
    QStringList openMods_;
    QString asks_;
    bool adjusted_ = false, usedWorktrees_ = false;
    Status status_;
    QPointer<TerminalInfo> terminal_;
    QList<TerminalInfo*> terminals_;
    QList<AgentInfo*> agents_;
    ObjectList panels_{"panel", this};
};

// 作为模型时按新建的顺序排列，每项的 workspace 是一个 Workspace
class Workspaces : public ObjectList {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("使用 Cerdr.workspaces")
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)  // 已经得到全部内容
    Q_PROPERTY(WorkspaceInfo* current READ current NOTIFY currentChanged)  // 正在显示的，可能为空
    // 显示的顺序：同一项目的排在一起，项目之间、项目之内都保持新建的顺序。不随状态变化
    Q_PROPERTY(QList<WorkspaceInfo*> order READ order NOTIFY orderChanged)
    // 需要用户处理的，最紧急、等得最久的在前
    Q_PROPERTY(QList<WorkspaceInfo*> waiting READ waiting NOTIFY orderChanged)
public:
    Workspaces(ServerLink* link, Terminals* terminals, QObject* parent);
    void load();

    bool ready() const { return ready_; }
    WorkspaceInfo* current() const { return current_; }
    QList<WorkspaceInfo*> order() const { return order_; }
    QList<WorkspaceInfo*> waiting() const { return waiting_; }

    Q_INVOKABLE void selectNext(int step);
    Q_INVOKABLE void selectWaiting();
    // what：folder、command（为空时打开 shell）、name；指定 mod 时以它为主体，不打开终端；指定 worktree 时先从 folder
    // 新建一个 git worktree，在其中打开，它的 branch 可以为空，由 cerdr 取名。完成后调用 done(r)，失败时 r.error 是原因
    Q_INVOKABLE void create(const QVariantMap& what, const QJSValue& done = {});

    // 以下只供窗口框架使用
    void goTo(WorkspaceInfo* w, PanelInfo* p = nullptr);  // p 为空时，转到其中最需要处理的面板
    // remove 是用户选择一起删除的 worktree
    void closeNow(WorkspaceInfo* w, const QVariantList& remove = {});
    // 它用过的、还在的 worktree，见 Worktrees::list。从来没有用过时立即得到
    void worktreesOf(WorkspaceInfo* w, std::function<void(QJsonArray)> done);
    void closePanel(PanelInfo* p);
    void usePanel(PanelInfo* p, const QString& mod);  // 换用另一个 mod
    // 保存 mod 在这个面板中的内容
    void savePanel(PanelInfo* p, const QString& mod, const QVariant& state);
    void restart(PanelInfo* p);
    // 用户拖动了分界线，w 为空时是整个窗口的：path 是切分树中的一层，sizes 是其中每一份的大小
    void resize(WorkspaceInfo* w, const QJsonArray& path, const QJsonArray& sizes, std::function<void()> done);
    // 把面板放到 to 的 edge，to 为空时是整个工作区的边缘
    void move(PanelInfo* p, const QString& to, const QString& edge);
    // 放弃用户的调整；把现在的摆放保存为新的 layout，done 的参数是错误说明，成功时为空
    void restoreLayout();
    void saveLayout(const QString& name, std::function<void(QString)> done);
    // 只试一试，得到放下后的切分树，不能放时为空
    void tryMove(PanelInfo* p, const QString& to, const QString& edge, std::function<void(QJsonObject)> done);

signals:
    void readyChanged();
    void currentChanged();
    void orderChanged();
    void arranged();  // 工作区、其中的面板或者状态有变化，都已经重新计算
    void closeRequested(WorkspaceInfo* workspace);
    void panelCloseRequested(PanelInfo* panel);  // 关闭前可能要请用户确认
    void modSwitchRequested(PanelInfo* panel, const QString& mod);
    void panelWanted(PanelInfo* panel);  // 转到这个面板
    void failed(const QString& message);

private:
    friend class WorkspaceInfo;  // 它的操作由这里发出
    void received(const QJsonObject& m);
    WorkspaceInfo* find(const QString& id) const;
    WorkspaceInfo* put(const QJsonObject& info);
    void drop(WorkspaceInfo* w);
    void setCurrent(WorkspaceInfo* w);
    void refresh();
    void arrange();
    void nameAll();
    void request(const QString& method, const QJsonObject& params);

    ServerLink* link_;
    Terminals* terminals_;
    QList<WorkspaceInfo*> order_, waiting_;
    WorkspaceInfo* current_ = nullptr;
    bool ready_ = false;
};
