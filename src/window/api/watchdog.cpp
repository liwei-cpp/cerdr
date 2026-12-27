#include "watchdog.h"

#include <QPointerEvent>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QThread>
#include <pthread.h>
#include <time.h>

#include "panel.h"

Watchdog* Watchdog::current_ = nullptr;

Watchdog::~Watchdog() {
    if (current_ == this) current_ = nullptr;
    if (!thread_.joinable()) return;
    {
        const std::lock_guard lock(mutex_);
        ending_ = true;
    }
    wake_.notify_all();
    thread_.join();
}

void Watchdog::watch(QQmlEngine* engine) {
    if (engine_) return;
    engine_ = engine;
    current_ = this;
#ifdef __linux__
    pthread_getcpuclockid(pthread_self(), &clock_);
#else
    clock_ = CLOCK_MONOTONIC;
#endif
    // 其它 mod 的绑定也会因为中断而出错。第一次出错时，卡住的代码已经停下，立即恢复，少影响一些
    connect(engine, &QQmlEngine::warnings, this, &Watchdog::check);
    thread_ = std::thread([this] { run(); });
}

void Watchdog::run() {
    const auto now = [this] {
        timespec t{};
        clock_gettime(clock_, &t);
        return t.tv_sec * 1000 + t.tv_nsec / 1000000;
    };
    quint64 seen = 0;
    long since = 0;
    std::unique_lock lock(mutex_);
    while (!wake_.wait_for(lock, std::chrono::milliseconds(limit_ / 10), [this] { return ending_; })) {
        const quint64 busy = busy_;
        if (busy != seen) {
            seen = busy;
            since = now();
        } else if (busy && !interrupted_ && now() - since >= limit_) {
            interrupted_ = true;
            engine_->setInterrupted(true);
        }
    }
}

bool Watchdog::resume() {
    if (!interrupted_) return false;
    const std::lock_guard lock(mutex_);
    if (!interrupted_.exchange(false)) return false;
    engine_->setInterrupted(false);
    return true;
}

void Watchdog::check() {
    // 没有正在进行的，说明事件恰好在中断时处理完了
    if (resume() && turn_) turn_->stopped_ = true;
}

Watchdog::Turn::Turn(QObject* receiver, const QEvent* event) : dog_(current_) {
    if (!dog_) return;
    dog_->check();
    outer_ = std::exchange(dog_->turn_, this);
    if (!outer_) dog_->busy_ = ++dog_->count_;
    receiver_ = receiver;
    if (!event || !event->isPointerEvent() || !receiver->isWindowType()) return;
    const auto* pointer = static_cast<const QPointerEvent*>(event);
    if (pointer->points().isEmpty()) return;
    const QEventPoint& point = pointer->points().constFirst();
    at_ = point.scenePosition();
    // 按下以后，移动和松开都归同一个元素，不管现在在什么位置
    if (QObject* grabber = pointer->exclusiveGrabber(point)) receiver_ = grabber;
    else if (const auto passive = pointer->passiveGrabbers(point); !passive.isEmpty()) receiver_ = passive.constFirst();
}

Watchdog::Turn::~Turn() {
    if (!dog_) return;
    dog_->check();
    dog_->turn_ = outer_;
    if (!outer_) dog_->busy_ = 0;
    if (!stopped_) return;
    const Panel* p = panel();
    emit dog_->stopped(p ? p->mod : QString());
}

bool Watchdog::Turn::stopped() {
    if (dog_) dog_->check();
    return std::exchange(stopped_, false);
}

Panel* Watchdog::Turn::panel() const {
    if (const auto* window = qobject_cast<QQuickWindow*>(receiver_)) {
        Panel* found = nullptr;
        QPointF at = at_;
        for (QQuickItem* i = window->contentItem(); i;) {
            if (auto* p = qobject_cast<Panel*>(i)) found = p;
            QQuickItem* child = i->childAt(at.x(), at.y());
            if (child) at = i->mapToItem(child, at);
            i = child;
        }
        return found;
    }
    for (QObject* o = receiver_; o;) {
        if (auto* p = qobject_cast<Panel*>(o)) return p;
        const auto* item = qobject_cast<QQuickItem*>(o);
        o = item && item->parentItem() ? item->parentItem() : o->parent();
    }
    return nullptr;
}

bool Application::notify(QObject* receiver, QEvent* event) {
    // 其它线程的事件也会经过这里
    if (QThread::currentThread() != thread()) return QGuiApplication::notify(receiver, event);
    const Watchdog::Turn turn(receiver, event);
    return QGuiApplication::notify(receiver, event);
}
