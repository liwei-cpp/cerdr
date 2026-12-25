// 加载一个 mod 并显示它的界面。加载失败时改用下一个能提供同一功能的 mod；
// mod 的文件更新后重新加载，新版本有错误时继续显示上一个可用版本。
#pragma once
#include <QPointer>
#include <QQmlContext>
#include <QQuickItem>
#include <QSet>
#include <QTimer>

#include "cerdr_api.h"
#include "panel.h"

class PanelHost : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(PanelInfo* info READ info WRITE setInfo NOTIFY infoChanged REQUIRED)
    Q_PROPERTY(Panel* panel READ panel NOTIFY panelChanged)  // 没有可用的 mod 时为空
public:
    using QQuickItem::QQuickItem;
    ~PanelHost() override;

    PanelInfo* info() const { return info_; }
    void setInfo(PanelInfo* i);
    Panel* panel() const { return panel_; }
    Q_INVOKABLE void takeFocus();

signals:
    void infoChanged();
    void panelChanged();
    void closeRequested();
    void restartRequested();
    void failed(const QString& message);  // 出错的 mod 修好以后为空

protected:
    void componentComplete() override;
    void geometryChange(const QRectF& now, const QRectF& before) override;

private:
    void choose();
    QString load(const ModInfo& mod);  // 返回错误说明，成功时为空
    void save();
    // 告诉正在等待结果的一方：完成或失败。没有人在等时返回 false
    bool answer(const QString& method, const QString& key, const QJsonValue& value);
    void discard();

    QPointer<PanelInfo> info_;
    QPointer<CerdrApi> api_;
    QPointer<Panel> panel_;
    QPointer<QQmlContext> context_;
    QString mod_, revision_;          // 正在显示的
    QSet<QString> failed_;            // 已经知道有错误的版本
    QString broken_;                  // 最近出错的 mod
    QTimer saveDelay_;
};
