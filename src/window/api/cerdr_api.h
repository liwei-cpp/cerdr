// mod 能使用的全部能力的入口，在 QML 中写作 Cerdr.xxx。
// 增加一种能力时，在这里增加一个对象（docs/architecture.md 第 1 节）。
#pragma once
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QRegularExpression>
#include <QtQml/qqmlregistration.h>
#include <optional>

#include "agent_guide.h"
#include "agents.h"
#include "catalog.h"
#include "clipboard_image.h"
#include "compare.h"
#include "edit_confirm.h"
#include "styles.h"
#include "path_kinds.h"
#include "server_link.h"
#include "terminals.h"
#include "theme.h"
#include "translator.h"
#include "watchdog.h"
#include "workspaces.h"
#include "worktrees.h"

class QQmlEngine;

class CerdrApi : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(Cerdr)
    QML_SINGLETON
    Q_PROPERTY(Workspaces* workspaces READ workspaces CONSTANT)
    Q_PROPERTY(Agents* agents READ agents CONSTANT)
    Q_PROPERTY(Terminals* terminals READ terminals CONSTANT)
    Q_PROPERTY(Worktrees* worktrees READ worktrees CONSTANT)
    Q_PROPERTY(Theme* theme READ theme CONSTANT)
    Q_PROPERTY(AgentGuide* guide READ guide CONSTANT)
    Q_PROPERTY(EditConfirm* confirm READ confirm CONSTANT)
    Q_PROPERTY(Styles* styles READ styles CONSTANT)
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY settingsChanged)  // 用户的 settings.json
    // 界面可以使用的语言，每项有 id 和 name（用这种语言自己的文字写）
    Q_PROPERTY(QVariantList interfaceLanguages READ interfaceLanguages CONSTANT)
    // 用户能打开的全部 mod，每项有 id、title、description（可能为空）、icon（可能为空）、multiple（能同时打开几个）和 scope
    Q_PROPERTY(QVariantList mods READ mods NOTIFY modsChanged)
    // 工具栏上的按钮：layout 指定的，然后是最近使用的。每项有 mod、function、title、icon、multiple
    Q_PROPERTY(QVariantList toolbar READ toolbar NOTIFY modsChanged)
    // 功能 → title、providers（能提供它的 mod，下次会使用的在前）和 pinned（固定使用的，没有时为空）
    Q_PROPERTY(QVariantMap functions READ functions NOTIFY modsChanged)
    // 正在使用的 layout：id 是名称，安全模式下为空；adjusted 表示用户调整过面板的摆放；options 是它的参数，每项有
    // id、type、description、value 等，与 layout 文件中的相同，另有 texts（values 怎样显示）。改变用 call("layout.set", { name, value })，
    // 全部恢复成默认的用 call("layout.reset")。foldSide 是工作区列表所在的一列在窗口的哪一边，left 或 right，为空时不能收起；
    // folded 表示已经收起，用 call("layout.fold") 收起或展开
    Q_PROPERTY(QVariantMap layout READ layout NOTIFY modsChanged)
    // 可以选用的全部 layout，每项有 id、title、current、problem（不能使用的原因，能用时为空）和
    // missing（用到但没有安装的 mod，每项有 mod 和 from）。切换用 call("layout.use", { name: id })
    Q_PROPERTY(QVariantList layouts READ layouts NOTIFY modsChanged)
    // 功能 → 使用它的快捷键，例如 "Ctrl+Shift+N"。没有快捷键的功能不在其中
    Q_PROPERTY(QVariantMap shortcuts READ shortcuts NOTIFY modsChanged)
    // 剪贴板里是图片，这时粘贴应当用 Panel.pasteImage，而不是粘贴文字
    Q_PROPERTY(bool clipboardImage READ clipboardImage NOTIFY clipboardChanged)
public:
    explicit CerdrApi(QObject* parent = nullptr);
    // 与 object 属于同一个 QML 引擎的实例
    static CerdrApi* of(const QObject* object);
    static CerdrApi* of(QQmlEngine* engine);

    // 使用一个功能：由 cerdr 选择 mod，在当前工作区中打开面板
    Q_INVOKABLE void call(const QString& function, const QVariantMap& input = {});
    // 在当前工作区中打开一个 mod，并记为最近使用。只能打开一个的，已经打开时转到它；
    // 它能做的事已经有另一个 mod 在做时，换成它，与点击标题栏相同
    Q_INVOKABLE void open(const QString& mod);
    // open 会转到或者换掉的面板，为空时会新打开一个
    Q_INVOKABLE PanelInfo* panelFor(const QString& mod) const;
    // 与按下工具栏按钮相同：没有显示时打开，已经显示时关闭。可以同时打开多个的 mod 总是再打开一个
    Q_INVOKABLE void toggle(const QString& mod, const QString& function = {});
    // 以后总用这个 mod 提供某个功能，为空时取消
    Q_INVOKABLE void pin(const QString& function, const QString& mod);
    // 现在的语言的全部译文，WebPage 交给网页
    Q_INVOKABLE QJsonObject translations() const;
    // 修改用户的 settings.json 中的一项，value 为 null 时去掉它，即恢复默认。只能改 language、focus 和 sounds
    Q_INVOKABLE void changeSetting(const QString& name, const QVariant& value);
    // 按触发规则处理一次点击。on 为 click.url 时 values 中是 url，click.path（文件）时是 path 和 line，
    // click.folder（目录）时是 path
    Q_INVOKABLE void trigger(const QString& on, const QVariantMap& values);
    // 这台电脑安装的字体，fixedOnly 时只有等宽的
    Q_INVOKABLE QStringList fonts(bool fixedOnly = false) const;
    // 用来显示的路径，用户目录写成 ~
    Q_INVOKABLE QString shortPath(const QString& path) const;
    // 处理这个文件的语言支持，例如 clangd，没有时为 null。各项与 mod.json 中 languages 的相同，另有 mod。
    // 启动它用 Panel.startLanguage
    Q_INVOKABLE QVariant language(const QString& path) const;
    // 按行比较两段文字，结果与 git diff 中 @@ 开头的各段格式相同。相同时为空
    Q_INVOKABLE QString compare(const QString& before, const QString& after) const { return compareLines(before, after); }
    // 在窗口底部显示一条提示
    Q_INVOKABLE void notify(const QString& message) { emit notified(message); }

    Workspaces* workspaces() { return &workspaces_; }
    Agents* agents() { return agents_; }
    Terminals* terminals() { return &terminals_; }
    Worktrees* worktrees() { return &worktrees_; }
    Theme* theme() { return &theme_; }
    AgentGuide* guide() { return &guide_; }
    EditConfirm* confirm() { return &confirm_; }
    Styles* styles() { return &styles_; }
    QVariantMap settings() const { return settings_; }
    QVariantList interfaceLanguages() const { return Translator::languages(); }
    QVariantList mods() const { return catalog_.openable(); }
    QVariantList toolbar() const { return catalog_.toolbar(); }
    QVariantMap functions() const { return catalog_.functions(); }
    QVariantMap shortcuts() const;
    bool clipboardImage() const { return clipboardHasImage(); }
    QVariantMap layout() const { return catalog_.layout(); }
    QVariantList layouts() const { return catalog_.layouts(); }

    // 以下只供 C++ 使用，不提供给 mod
    ServerLink* link() { return &link_; }
    Catalog* catalog() { return &catalog_; }
    Watchdog* watchdog() { return &watchdog_; }
    PathKinds* pathKinds() { return &pathKinds_; }
    void connectServer(bool safe);
    // 执行一条触发规则
    void run(const QJsonObject& trigger, const QVariantMap& values, const QString& mod = {});
    // above 是临时界面，新打开的盖在它上面，关掉以后回到它。为空时代替现在的临时界面
    void start(const QString& function, const QVariantMap& input, const QString& mod, PanelInfo* above = nullptr);
    void press(const QString& function, const QString& mod);
    void runInTerminal(const QString& command, const QString& cwd);  // 在当前工作区中打开一个终端，没有工作区时新建
    bool hasButton(const QString& function) const;
    bool handles(const QString& on, const QVariantMap& values) const;  // trigger 能不能做到：有规则，也有能用的 mod
    QPointer<PanelInfo> activePanel;  // 用户正在使用的面板
    QString startFolder;              // 启动时所在的目录

signals:
    void clipboardChanged();
    void settingsChanged();
    void modsChanged();
    void notified(const QString& message);
    void operationRequested(const QString& function, const QVariantMap& input);  // cerdr 自己提供的功能
    void panelOpened(const QString& panel);           // 用户在工作区中打开了一个面板
    void windowPanelOpened(const QJsonObject& info, PanelInfo* above);  // 打开了整个窗口共用的面板，见 start

private:
    void openPanel(QJsonObject params, PanelInfo* above = nullptr);
    std::optional<QJsonObject> ruleFor(const QString& on, const QVariantMap& values) const;
    QVariant variable(const QString& name, const QVariantMap& values) const;

    ServerLink link_;
    PathKinds pathKinds_{&link_};
    Catalog catalog_;
    Terminals terminals_;
    Workspaces workspaces_;
    Agents* const agents_ = new Agents(&workspaces_);
    Worktrees worktrees_;
    Theme theme_;
    AgentGuide guide_;
    EditConfirm confirm_;
    Styles styles_{this};
    Watchdog watchdog_;
    QVariantMap settings_;
    mutable QHash<QString, QRegularExpression> patterns_;
    bool safe_ = false;
};
