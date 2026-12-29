// 各个 mod 的样式：现在用的是哪一种，请 AI 生成，恢复原样，换回以前的。在 QML 中写作 Cerdr.styles。
#pragma once
#include <QJSValue>
#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class CerdrApi;
class PanelInfo;
class TerminalInfo;

class Styles : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("使用 Cerdr.styles")
    // 能调整的 mod，每项有 id、title、icon、from（现在的样式写在哪里：layout、user 表示用户为这个 layout 选用的、
    // settings，为空时是原样）和 earlier（以前用过的，新的在前，每项有 version 和 icon）
    Q_PROPERTY(QVariantList mods READ mods NOTIFY changed)
    Q_PROPERTY(QStringList unused READ unused NOTIFY changed)  // 正在使用的 layout 写了样式，但是没有安装的 mod
public:
    explicit Styles(CerdrApi* api);

    QVariantList mods() const;
    QStringList unused() const;

    // 以下操作完成后都调用 done(r)，失败时 r.error 是原因。
    // 请 AI 为这些 mod 做新的样式，现在的先收起来。当前工作区里做过样式的 agent 空闲时交给它，否则打开一个终端运行新的。
    // 会使用用户的额度，因此只在用户点击时调用
    Q_INVOKABLE void generate(const QStringList& mods, const QJSValue& done = {});
    // 请 AI 按用户的要求修改现在的样式：转到做它的那个终端，已经关闭时与 generate 相同
    Q_INVOKABLE void adjust(const QString& mod, const QJSValue& done = {});
    Q_INVOKABLE void reset(const QString& mod, const QJSValue& done = {});  // 恢复原样，现在的先收起来
    Q_INVOKABLE void use(const QString& mod, const QString& version, const QJSValue& done = {});  // 换回以前的

signals:
    void changed();

private:
    // 做过的一次。在新的终端里做时，用命令中写的名称找到它；交给已有的终端时，是它的地址
    struct Job {
        QString name, term, layout;
        QStringList mods;
    };
    void start(const QStringList& mods, bool fresh, const QJSValue& done);
    TerminalInfo* terminalOf(const PanelInfo* p) const;  // 其中的程序已经结束时为空
    PanelInfo* panelOf(const Job& job) const;
    PanelInfo* idlePanel() const;  // 当前工作区里做过样式、现在空闲的 agent，没有时为空

    CerdrApi* api_;
    QList<Job> jobs_;  // 新的在前
};
