// 已安装的 mod、功能、layout、触发规则和设置，内容来自 server，这里只保存一份。
// 选择和位置都由 server 决定，见 src/server/choices.h。只供 C++ 使用。
#pragma once
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QKeySequence>
#include <QObject>
#include <QUrl>
#include <QVariantMap>
#include <functional>

class ServerLink;

struct ModInfo {
    QString id, title, revision;
    QUrl main, icon;  // 入口 QML 文件；图标可能没有
    bool openable = false, multiple = false, bundled = false;
    QString problem;                 // 已经发现它不能用，是原因
    QString plugin, pluginRevision;  // C++ 部分所在的子目录和版本，没有时为空
    QVariantMap options;             // 选项现在的值，文件是网址
};

struct FunctionInfo {
    QString title;
    QStringList providers, required;  // 能提供它的 mod；必需的输入
    bool builtin = false;             // 由 cerdr 自己提供
    QString pinned;                   // 固定使用的 mod，可能已经卸载
    bool confirms = false;            // 代替 agent 在终端里的询问，用户不能自己打开
};

class Catalog : public QObject {
    Q_OBJECT
public:
    Catalog(ServerLink* link, QObject* parent);
    void load(bool safe, std::function<void()> then);  // then 在读到以后执行

    bool safe() const { return safe_; }
    const ModInfo* mod(const QString& id) const;
    const FunctionInfo* function(const QString& id) const;
    QVariantMap functions() const;               // 供 mod 使用
    QString bar() const { return bar_; }  // 显示面板标题栏的 mod
    QStringList effects() const { return effects_; }  // layout 的效果，依次画在每个面板上层，用 mod() 取得
    // 用户能打开的全部 mod，以及工具栏上的按钮，供 mod 使用
    QVariantList openable() const { return openable_; }
    QVariantList toolbar() const { return toolbar_; }
    QStringList functionsOf(const QString& mod) const;  // 它能提供、用户能打开的功能
    // 优先的在前
    const QList<QJsonObject>& triggers() const { return triggers_; }
    // Qt 能识别的写法，不是快捷键时为空
    static QKeySequence keysOf(const QJsonObject& trigger);
    QJsonObject window() const { return window_; }
    QVariantMap layout() const { return layout_; }
    // 样式为 mod 中的一个部件写明的，见 look.h。mod 为空时是公用控件的。颜色是 QColor，图片是网址
    QVariantMap part(const QString& mod, const QString& name) const { return parts_.value(parts_.contains(mod) ? mod : QString()).value(name); }
    // 处理这个文件的语言支持，内容见 docs/writing-mods.md“语言支持”。没有时为空
    QVariantMap language(const QString& path) const;
    QVariantList styles() const { return styles_; }         // 见 styles.h
    QStringList unusedStyles() const { return unusedStyles_; }
    QVariantList layouts() const { return layouts_; }  // 可以选用的全部 layout，供 mod 使用
    // 整个窗口和整个工作区后面的图片：window 和 workspace，各有 path 和 fit，没有时为空
    QVariantMap images() const { return images_; }
    QString layoutRevision() const { return layoutRevision_; }  // layout 文件夹中的文件有变化时随之变化
    bool asks() const { return asks_; }  // 正在使用的 layout 缺少 mod，还没有问过用户
    QVariantMap settings() const { return settings_; }
    QVariantMap theme() const { return theme_; }  // 见 theme.h
    QStringList problems() const { return problems_; }

signals:
    void aboutToReplace();  // 有 mod 的文件变化了，旧的缓存不能再用
    void changed();

private:
    void apply(const QJsonObject& m);

    ServerLink* link_;
    QHash<QString, ModInfo> mods_;
    QHash<QString, FunctionInfo> functions_;
    QHash<QString, QHash<QString, QVariantMap>> parts_;  // mod → 部件的名称 → 写明的样子
    QVariantList openable_, toolbar_, layouts_, styles_;
    QHash<QString, QVariantMap> languages_;  // 文件名的结尾 → 语言支持
    QStringList effects_, unusedStyles_;
    QList<QJsonObject> triggers_;
    QJsonObject window_;
    QVariantMap settings_, theme_, layout_, images_;
    QStringList problems_;
    QString bar_, layoutRevision_;
    bool safe_ = false, asks_ = false;
};
