// 鼠标在窗口里移动，没有按着键。不用 HoverHandler：网页、终端和列表各自处理鼠标，被它们盖住时收不到。
#pragma once
#include <QPointer>
#include <QQuickWindow>
#include <QtQml/qqmlregistration.h>

class PointerWatch : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickWindow* window READ window WRITE setWindow NOTIFY windowChanged)
public:
    QQuickWindow* window() const { return window_; }
    void setWindow(QQuickWindow* w);

signals:
    void windowChanged();
    // from 是上一次的位置，刚刚从窗口外面进来时是 (-1, -1)
    void moved(QPointF from, QPointF to);

private:
    bool eventFilter(QObject* o, QEvent* e) override;

    static constexpr QPointF kOutside{-1, -1};
    QPointer<QQuickWindow> window_;
    QPointF last_ = kOutside;
};
