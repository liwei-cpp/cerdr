// 一个图标，填满自己的大小。SVG 中写作 currentColor 的地方使用 color，因此随主题变化；其它图片照原样显示。
#pragma once
#include <QColor>
#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QUrl>

#include "theme.h"

class Icon : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QUrl source READ source WRITE setSource NOTIFY sourceChanged)
    // source 是相对的路径时，从这个元素写在哪个文件里算起，默认是自己。供把 source 转交给它的控件使用
    Q_PROPERTY(QQuickItem* relativeTo READ relativeTo WRITE setRelativeTo NOTIFY relativeToChanged)
    Q_PROPERTY(QColor color READ color WRITE setColor RESET resetColor NOTIFY colorChanged)  // 默认是主题的 icon
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)  // 读到了图片
public:
    explicit Icon(QQuickItem* parent = nullptr);
    QUrl source() const { return source_; }
    void setSource(const QUrl& source);
    QQuickItem* relativeTo() const { return relativeTo_; }
    void setRelativeTo(QQuickItem* item);
    QColor color() const { return color_.isValid() || !theme_ ? color_ : theme_->icon(); }
    void setColor(const QColor& color);
    void resetColor() { setColor({}); }
    bool ready() const { return !image_.isNull(); }

signals:
    void sourceChanged();
    void relativeToChanged();
    void colorChanged();
    void readyChanged();

protected:
    void componentComplete() override;
    void geometryChange(const QRectF& now, const QRectF& before) override;
    void itemChange(ItemChange change, const ItemChangeData& data) override;
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;

private:
    void read();
    void draw();

    QUrl source_;
    QPointer<QQuickItem> relativeTo_;
    QColor color_;
    QPointer<Theme> theme_;
    QByteArray data_;  // 文件的内容
    QImage image_;
    bool replaced_ = false;  // image_ 还没有交给场景图
};
