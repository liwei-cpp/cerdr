// 测量速度。要单独运行，不能与其它测试同时进行。
#include <QDirIterator>
#include <QElapsedTimer>

#include "window_test.h"

namespace {

bool onBattery() {
    QDirIterator supplies("/sys/class/power_supply", QDir::Dirs | QDir::NoDotAndDotDot);
    const auto read = [](const QString& path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll().trimmed() : QByteArray();
    };
    while (supplies.hasNext()) {  // USB 接口也会列在这里，只看电池
        const QString d = supplies.next();
        if (read(d + "/type") == "Battery" && read(d + "/status") == "Discharging") return true;
    }
    return false;
}

}  // namespace

class SpeedTest : public WindowTest {
    Q_OBJECT
private slots:
    void speed() {
        // 最不利的情况：整屏都是中文，每行都变化
        type("i=0; while [ $i -lt 200 ]; do echo \"$i 正在检查这个项目里的全部文件，请稍等片刻 reading src/main.cpp 第 $i 行\"; i=$((i+1)); done");
        QTRY_VERIFY(shows("第 199 行"));
        QTest::qWait(100);
        double worst = 0, sum = 0;
        int n = 0, rows = 0;
        for (int i = 0; i < 40; ++i) {
            const QPointF at = view_->mapToScene({100, 100});
            const int before = view_->paintCount();
            QWheelEvent e(at, at, {}, {0, i % 20 < 10 ? 120 : -120}, {}, {},
                          Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(win_, &e);
            QTest::qWait(16);
            // 没有重新绘制时，留下的是之前的数字，不能重复计算
            if (view_->paintCount() == before || view_->lastPaintRows() < view_->rows() / 2) continue;
            worst = std::max(worst, view_->lastPaintMs());
            sum += view_->lastPaintMs();
            rows = view_->lastPaintRows();
            ++n;
        }
        shot("chinese");
        qInfo("整屏中文滚动：%d 行，平均 %.2f 毫秒，最慢 %.2f 毫秒（%d 次）", rows, sum / std::max(1, n), worst, n);
        if (onBattery()) QSKIP("正在使用电池，处理器会降低速度，只记录结果，不判断是否合格");
        QVERIFY(n > 20);
        QVERIFY2(sum / n < 16.7, "平均每帧超过一次屏幕刷新的时间");
    }

    void panelSpeed() {
        installMod("quick", "\"placement\": \"bottom\"", "Panel { Text { objectName: \"quick\"; text: \"ok\" } }\n");
        QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod("quick"));
        double worst = 0;
        QStringList times;
        for (int i = 0; i < 5; ++i) {
            QElapsedTimer t;
            t.start();
            CerdrApi::of(engine_.get())->link()->request("panel.open", {{"mod", "quick"}, {"workspace", current()}}, nullptr);
            while (!item("quick") && t.elapsed() < 2000) QCoreApplication::processEvents();
            times << QString::number(double(t.nsecsElapsed()) / 1e6, 'f', 1);
            worst = std::max(worst, double(t.nsecsElapsed()) / 1e6);
            QVERIFY(item("quick"));
            QMetaObject::invokeMethod(item("quick")->parentItem(), "close");
            QTRY_VERIFY(!item("quick"));
        }
        qInfo("打开一个面板，从请求到出现：%s 毫秒", qPrintable(times.join("、")));
        QVERIFY(worst < 50);
        QTRY_VERIFY(findView());
    }
};

CERDR_TEST_MAIN(SpeedTest)
#include "speed_test.moc"
