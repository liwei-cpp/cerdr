// 窗口框架需要、但不提供给 mod 的内容：连接状态，以及整个窗口共用的面板。
#pragma once
#include <QQmlEngine>

#include "cerdr_api.h"

class Shell : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(bool safe READ safe NOTIFY catalogChanged)
    Q_PROPERTY(QStringList problems READ problems NOTIFY catalogChanged)
    Q_PROPERTY(bool asks READ asks NOTIFY catalogChanged)  // 要问用户是否安装 layout 缺少的 mod
    Q_PROPERTY(ObjectList* panels READ panels CONSTANT)      // layout 指定的，例如列表
    Q_PROPERTY(QJsonObject tree READ tree NOTIFY catalogChanged)  // panels 怎样摆放
    Q_PROPERTY(QVariantMap images READ images NOTIFY catalogChanged)  // window 和 workspace 后面的图片，见 catalog.h
    Q_PROPERTY(QVariantList shortcuts READ shortcuts NOTIFY catalogChanged)  // 触发规则中的快捷键
    Q_PROPERTY(PanelInfo* activePanel READ activePanel WRITE setActivePanel NOTIFY activePanelChanged)
    Q_PROPERTY(QStringList effects READ effects NOTIFY effectsChanged)  // layout 的效果，依次画在每个面板上层
    Q_PROPERTY(ObjectList* overlays READ overlays CONSTANT)  // 临时打开的，盖住工作区，例如新建界面。只显示最后一个
public:
    static Shell* create(QQmlEngine* engine, QJSEngine*);
    Shell(QQmlEngine* engine, CerdrApi* api);

    bool connected() const { return api_->link()->ready(); }
    QString error() const { return api_->link()->error(); }
    bool safe() const { return api_->catalog()->safe(); }
    QStringList problems() const { return api_->catalog()->problems(); }
    bool asks() const { return api_->catalog()->asks(); }
    ObjectList* panels() { return &panels_; }
    QJsonObject tree() const { return api_->catalog()->window()["tree"].toObject(); }
    ObjectList* overlays() { return &overlays_; }

    // 连接后台程序，没有运行时先启动它
    Q_INVOKABLE void open(bool safe, const QString& folder) {
        api_->startFolder = folder;
        api_->connectServer(safe);
    }
    QVariantList shortcuts() const;
    Q_INVOKABLE void press(int index) { api_->run(api_->catalog()->triggers().value(index), {}); }
    // 用户正在使用的面板，触发规则中的 $pane 指它
    PanelInfo* activePanel() const { return api_->activePanel; }
    void setActivePanel(PanelInfo* p) {
        if (p == api_->activePanel) return;
        if (api_->activePanel) api_->activePanel->setActive(false);
        api_->activePanel = p;
        if (p) p->setActive(true);
        emit activePanelChanged();
    }
    Q_INVOKABLE void closePanel(PanelInfo* p);
    // 面板的标题栏，由提供 panel.bar 的 mod 显示
    QVariantMap images() const { return api_->catalog()->images(); }
    // 图片文件的地址。layout 文件夹中的内容变化后不同，这样会重新读取
    Q_INVOKABLE QUrl picture(const QString& path) const {
        QUrl url = QUrl::fromLocalFile(path);
        url.setQuery(api_->catalog()->layoutRevision());
        return url;
    }
    Q_INVOKABLE PanelInfo* bar(PanelInfo* p) { return attached(p, QStringLiteral("panel.bar"), api_->catalog()->bar()); }
    // 面板上层的一个效果，见 effects
    QStringList effects() const { return effects_; }
    Q_INVOKABLE PanelInfo* effect(PanelInfo* p, const QString& id) { return attached(p, {}, id); }
    Q_INVOKABLE void usePanel(PanelInfo* p, const QString& mod) { api_->workspaces()->usePanel(p, mod); }
    Q_INVOKABLE void closeWorkspace(WorkspaceInfo* w, const QVariantList& worktrees) { api_->workspaces()->closeNow(w, worktrees); }
    Q_INVOKABLE void worktreesOf(WorkspaceInfo* w, const QJSValue& done);
    Q_INVOKABLE void restartPanel(PanelInfo* p) { api_->workspaces()->restart(p); }
    // 用户的调整，见 Workspaces。tryMove 的 done 得到放下后的切分树
    Q_INVOKABLE void resize(WorkspaceInfo* w, const QJsonArray& path, const QJsonArray& sizes, const QJSValue& done) {
        api_->workspaces()->resize(w, path, sizes, [done] { done.call(); });
    }
    Q_INVOKABLE void restoreLayout() { api_->workspaces()->restoreLayout(); }
    Q_INVOKABLE void saveLayout(const QString& name, const QJSValue& done) {
        api_->workspaces()->saveLayout(name, [done](const QString& error) { done.call({error}); });
    }
    Q_INVOKABLE void useLayout(const QString& name, const QJSValue& done);  // done 得到错误的说明，成功时为空
    // 正在使用的 layout 的一个参数，value 为空时换成下一个。done 同上
    Q_INVOKABLE void setLayoutOption(const QString& name, const QVariant& value, const QJSValue& done);
    Q_INVOKABLE void resetLayoutOptions(const QJSValue& done);
    Q_INVOKABLE void fold(bool on) { api_->link()->request("layout.fold", {{"folded", on}}, {}); }  // 列表所在的一列
    Q_INVOKABLE void markAsked() { api_->link()->request("layout.asked", {}, {}); }
    // done 得到装好的 mod、没有装上的（mod 和 message），以及都没有进行时的错误
    Q_INVOKABLE void installMods(const QString& layout, const QStringList& mods, const QJSValue& done);
    // 安装、更新、退回和卸载：what 是 list、look、install、swap 或 remove，见 docs/protocol.md 的 package.*。done 得到应答和错误
    Q_INVOKABLE void packages(const QString& what, const QJsonObject& given, const QJSValue& done);
    Q_INVOKABLE void movePanel(PanelInfo* p, const QString& to, const QString& edge) { api_->workspaces()->move(p, to, edge); }
    Q_INVOKABLE void tryMove(PanelInfo* p, const QString& to, const QString& edge, const QJSValue& done) {
        api_->workspaces()->tryMove(p, to, edge, [this, done](const QJsonObject& tree) {
            done.call({engine_->toScriptValue(tree)});
        });
    }

signals:
    void connectedChanged();
    void errorChanged();
    void catalogChanged();
    void activePanelChanged();
    void effectsChanged();

private:
    // 附在面板 p 上的，没有时建立。标题栏按功能区分，其余的按 mod 区分
    static PanelInfo* attached(PanelInfo* p, const QString& function, const QString& mod);
    QStringList effects_;
    void placePanels();
    void updateBars();
    static void clear(ObjectList& list, qsizetype keep = 0);  // 留下前面的几个

    QQmlEngine* engine_;
    CerdrApi* api_;
    QJsonArray layout_;
    ObjectList panels_{"panel", this}, overlays_{"panel", this};
};
