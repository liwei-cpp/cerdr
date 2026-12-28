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
    Q_PROPERTY(bool retryable READ retryable NOTIFY problemChanged)  // 没有可用的 mod 时，可以再试一次
    // 设置以后只用来看，画在这么大的范围上：鼠标和键盘都由下面的界面处理，其中的 mod 也不能改变鼠标的样式。
    // 这时自己的宽和高必须是 0：Qt 处理鼠标时，不在裁剪内容的元素范围内的，连同其中的全部跳过
    Q_PROPERTY(QSizeF covering READ covering WRITE cover)
    Q_PROPERTY(QQuickItem* substitute MEMBER substitute_)  // 没有可用的 mod 时，由它接收键盘输入
public:
    using QQuickItem::QQuickItem;
    ~PanelHost() override;

    PanelInfo* info() const { return info_; }
    void setInfo(PanelInfo* i);
    Panel* panel() const { return panel_; }
    QString problem() const { return problem_; }
    bool retryable() const;
    QSizeF covering() const { return covering_; }
    void cover(const QSizeF& size);
    QRectF clipRect() const override;
    Q_INVOKABLE void takeFocus();
    // 用户要求再试一次，结果与文件修改以后相同：能用就显示，不能用就再说明原因
    Q_INVOKABLE void retry();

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
    void itemChange(ItemChange change, const ItemChangeData& data) override;

private:
    void choose();
    QString load(const ModInfo& mod);  // 返回错误说明，成功时为空
    void report(const ModInfo& mod, const QString& message);
    void setProblem(const QString& p);
    void tell();        // 把 mod 报告的状态，或者为什么不能用，告诉面板
    void updateSeen();  // 用户是不是看得到它
    // 有 mod 的代码占用太久，已经中断。不知道是哪一个时为空
    void stopped(const QString& culprit);
    void retire(const QString& message);  // 不再使用现在的 mod，由别的代替
    void save();
    // 告诉正在等待结果的一方：完成或失败。没有人在等时返回 false
    bool answer(const QString& method, const QString& key, const QJsonValue& value);
    void tellKeep();  // 告诉后台，调用结束后面板要不要留着
    void discard();

    QPointer<PanelInfo> info_;
    QPointer<CerdrApi> api_;
    QPointer<Panel> panel_;
    QPointer<QQmlContext> context_;
    QString mod_, revision_;          // 正在显示的
    QString failed_, problem_;        // 已经报告过有错误的版本；原因
    QSizeF covering_;  // 没有设置时无效
    bool recorded_ = false;           // 后台已经记下 failed_
    QPointer<QQuickItem> substitute_;
    QMetaObject::Connection watching_;  // 所在的窗口有没有焦点
    QTimer unusableDelay_;            // 后台通常马上换成别的 mod，因此稍等再说不能用
    QElapsedTimer lastStop_;          // 上一次被中断
    QTimer saveDelay_;
};
