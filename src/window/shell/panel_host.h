// 加载一个 mod 并显示它的界面。加载失败时告诉后台，由后台决定换成哪一个；
// mod 的文件更新后重新加载，新版本有错误时继续显示上一个可用版本。
#pragma once
#include <QElapsedTimer>
#include <QPointer>
#include <QQmlContext>
#include <QQuickItem>
#include <QTimer>

#include "cerdr_api.h"
#include "panel.h"

class PanelHost : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(PanelInfo* info READ info WRITE setInfo NOTIFY infoChanged REQUIRED)
    Q_PROPERTY(Panel* panel READ panel NOTIFY panelChanged)  // 没有可用的 mod 时为空
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)  // 没有可用的 mod 时，是原因
public:
    using QQuickItem::QQuickItem;
    ~PanelHost() override;

    PanelInfo* info() const { return info_; }
    void setInfo(PanelInfo* i);
    Panel* panel() const { return panel_; }
    QString problem() const { return problem_; }
    Q_INVOKABLE void takeFocus();

signals:
    void infoChanged();
    void panelChanged();
    void problemChanged();
    void closeRequested();
    void restartRequested();
    void failed(const QString& message);

protected:
    void componentComplete() override;
    void geometryChange(const QRectF& now, const QRectF& before) override;

private:
    void choose();
    QString load(const ModInfo& mod);  // 返回错误说明，成功时为空
    void report(const ModInfo& mod, const QString& message);
    void setProblem(const QString& p);
    // 有 mod 的代码占用太久，已经中断。不知道是哪一个时为空
    void stopped(const QString& culprit);
    void retire(const QString& message);  // 不再使用现在的 mod，由别的代替
    void save();
    // 告诉正在等待结果的一方：完成或失败。没有人在等时返回 false
    bool answer(const QString& method, const QString& key, const QJsonValue& value);
    void discard();

    QPointer<PanelInfo> info_;
    QPointer<CerdrApi> api_;
    QPointer<Panel> panel_;
    QPointer<QQmlContext> context_;
    QString mod_, revision_;          // 正在显示的
    QString failed_, problem_;        // 已经报告过有错误的版本；原因
    QElapsedTimer lastStop_;          // 上一次被中断
    QTimer saveDelay_;
};
