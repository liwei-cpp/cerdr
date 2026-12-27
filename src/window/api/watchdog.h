// 中断连续占用界面线程的 JS，例如 mod 中的死循环，并找出是哪个面板。规则见 docs/mod-design.md 第 4 节“运行方式”。
//
// 所有的 mod 和界面在同一个线程。这里用另一个线程计时，时间到了就让 Qt 中断正在运行的 JS。
// Qt 不会说明中断了谁，因此处理每个事件时记下它是发给谁的（Turn），由此找到所属的面板。只供 C++ 使用。
#pragma once
#include <QGuiApplication>
#include <QPointF>
#include <QPointer>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

class Panel;
class QQmlEngine;

class Watchdog : public QObject {
    Q_OBJECT
public:
    explicit Watchdog(QObject* parent) : QObject(parent) {}
    ~Watchdog() override;
    void watch(QQmlEngine* engine);
    // JS 最多连续运行多久，毫秒。按实际占用处理器的时间计算，因此电脑很忙或者休眠时不会误判
    void setLimit(int ms) { limit_ = ms; }

    // 界面线程正在为 receiver 运行代码。可以嵌套，只追究最里面的
    class Turn {
    public:
        explicit Turn(QObject* receiver, const QEvent* event = nullptr);
        ~Turn();
        Q_DISABLE_COPY_MOVE(Turn)
        // 其间中断过。由调用者负责处理，不再发出 stopped
        bool stopped();

    private:
        friend class Watchdog;
        Panel* panel() const;

        QPointer<Watchdog> dog_;
        Turn* outer_ = nullptr;
        QPointer<QObject> receiver_;
        QPointF at_{-1, -1};  // 鼠标事件发给整个窗口，要按位置查找
        bool stopped_ = false;
    };

signals:
    // 中断了 mod 中的代码。不知道是哪个 mod 时为空，例如几个 mod 都在响应同一个变化
    void stopped(const QString& mod);

private:
    void run();
    bool resume();  // 刚刚中断过时恢复运行，返回 true
    void check();   // 刚刚中断过时，记在正在进行的 Turn 上

    static Watchdog* current_;
    QQmlEngine* engine_ = nullptr;
    Turn* turn_ = nullptr;
    std::atomic<int> limit_{2000};
    std::atomic<quint64> busy_{0};  // 正在处理第几个事件，空闲时为 0
    quint64 count_ = 0;
    std::atomic<bool> interrupted_{false};

    std::thread thread_;
    std::mutex mutex_;
    std::condition_variable wake_;
    bool ending_ = false;
    clockid_t clock_{};  // 界面线程占用处理器的时间
};

// 窗口程序和测试用它代替 QGuiApplication，使每个事件都在 Turn 中处理
class Application : public QGuiApplication {
public:
    using QGuiApplication::QGuiApplication;
    bool notify(QObject* receiver, QEvent* event) override;
};
