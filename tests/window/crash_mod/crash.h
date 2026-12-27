// 只供测试：让窗口程序崩溃的 mod
#pragma once
#include <QQuickItem>
#include <QTimer>
#include <csignal>

class Crash : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int after MEMBER after_)  // 加载以后多少毫秒，负数表示正在加载时
public:
    void componentComplete() override {
        QQuickItem::componentComplete();
        if (after_ < 0) std::raise(SIGKILL);  // 与崩溃相同，都来不及做任何事，但不留下核心转储
        QTimer::singleShot(after_, this, [] { std::raise(SIGKILL); });
    }

private:
    int after_ = -1;
};
