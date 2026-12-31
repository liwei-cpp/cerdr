#include "pointer_watch.h"

#include <QMouseEvent>
#include <utility>

void PointerWatch::setWindow(QQuickWindow* w) {
    if (w == window_) return;
    if (window_) window_->removeEventFilter(this);
    window_ = w;
    if (w) w->installEventFilter(this);
    emit windowChanged();
}

bool PointerWatch::eventFilter(QObject* o, QEvent* e) {
    if (e->type() == QEvent::Leave) {
        last_ = kOutside;
    } else if (e->type() == QEvent::MouseMove) {
        const auto* mouse = static_cast<QMouseEvent*>(e);
        const QPointF to = mouse->scenePosition(), from = std::exchange(last_, to);
        // 按着键拖动时只记下位置：松开以后，在那里再动一下不算移过去
        if (mouse->buttons() == Qt::NoButton && from != to) emit moved(from, to);
    }
    return QObject::eventFilter(o, e);
}
