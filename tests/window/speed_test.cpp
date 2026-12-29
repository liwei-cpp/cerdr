// 测量速度。要单独运行，不能与其它测试同时进行。
#include <QDirIterator>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTimer>

#include "theme.h"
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
    // 最不利的情况：整屏都是中文，每行都变化
    static constexpr auto kFill = "i=0; while [ $i -lt 200 ]; do echo \"$i 正在检查这个项目里的全部文件，请稍等片刻 reading src/main.cpp 第 $i 行\"; i=$((i+1)); done";

private slots:
    void speed() {
        type(kFill);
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

    // 间距、圆角和透明对整帧的影响。只有用显卡绘制时才有意义，见 CLAUDE.md；屏幕大小用 CERDR_TEST_SIZE=2560x1440 指定
    void frames() {
        if (win_->rendererInterface()->graphicsApi() == QSGRendererInterface::Software) QSKIP("没有用显卡绘制");
        CerdrApi::of(engine_.get())->call("terminal.open");
        QTRY_COMPARE(workspaces_->current()->panels()->count(), 2);
        QTest::qWait(300);
        view_->forceActiveFocus();
        QTRY_VERIFY(view_->hasActiveFocus());
        type(kFill);
        QTRY_VERIFY(shows("第 199 行"));
        const auto measure = [&](const QString& theme) {
            const Theme* now = CerdrApi::of(engine_.get())->theme();
            write("settings.json", "{ \"theme\": " + theme + " }");
            if (!QTest::qWaitFor([&] { return (now->radius() > 0) == theme.contains("radius"); })) return 1e9;
            QTest::qWait(300);
            int frames = 0;
            QElapsedTimer t;
            t.start();
            while (t.elapsed() < 1500) {
                const QPointF at = view_->mapToScene({100, 100});
                QWheelEvent e(at, at, {}, {0, frames % 20 < 10 ? 120 : -120}, {}, {}, Qt::NoScrollPhase, false);
                QCoreApplication::sendEvent(win_, &e);
                QEventLoop loop;
                const auto drawn = connect(win_, &QQuickWindow::frameSwapped, &loop, &QEventLoop::quit, Qt::QueuedConnection);
                QTimer::singleShot(200, &loop, &QEventLoop::quit);
                win_->update();
                loop.exec();
                disconnect(drawn);
                ++frames;
            }
            return double(t.nsecsElapsed()) / 1e6 / frames;
        };
        measure("{}");  // 刚开始时较慢，不算
        double plain = 0, fancy = 0;
        for (int i = 0; i < 3; ++i) {
            plain += measure("{}") / 3;
            fancy += measure("{ \"gap\": 8, \"radius\": 8, \"background\": \"#1e1e1ec0\" }") / 3;
        }
        qInfo("%d×%d，每帧：默认 %.1f 毫秒，有间距、圆角和透明 %.1f 毫秒", win_->width(), win_->height(), plain, fancy);
        write("settings.json", "{}");
        QMetaObject::invokeMethod(view_->parentItem(), "close");
        if (onBattery()) QSKIP("正在使用电池，处理器会降低速度，只记录结果，不判断是否合格");
        QVERIFY(fancy < plain * 1.5);
    }

    // 列表中的一项用部件来画，与直接写出颜色相比慢多少；样式写满时又慢多少
    void listSpeed() {
        installMod("bench", "\"area\": \"main\"", R"(Panel {
            id: root
            objectName: "bench"
            property int kind: 0
            property int count: 0
            readonly property Component plain: Rectangle {
                id: row
                required property int index
                width: 600; height: 34; radius: 4
                color: hover.hovered ? Cerdr.theme.hover : "transparent"
                HoverHandler { id: hover }
                Text {
                    x: 10; anchors.verticalCenter: parent.verticalCenter
                    text: "第 " + row.index + " 项"; textFormat: Text.PlainText; elide: Text.ElideRight
                    color: Cerdr.theme.textStrong; font.pixelSize: Cerdr.theme.fontSize
                }
                Text {
                    anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                    text: "说明 " + row.index; color: Cerdr.theme.textDim; font.pixelSize: Cerdr.theme.smallFontSize
                }
            }
            readonly property Component parts: ListRow {
                id: item
                required property int index
                width: 600
                PartText { look: item.look; x: 10; anchors.verticalCenter: parent.verticalCenter; text: "第 " + item.index + " 项"; elide: Text.ElideRight }
                PartText {
                    look: item.look; detail: true
                    anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                    text: "说明 " + item.index
                }
            }
            Column { visible: false; Repeater { model: root.count; delegate: root.kind ? root.parts : root.plain } }
            ListView { objectName: "benchList"; anchors.fill: parent; model: 20000; delegate: root.kind ? root.parts : root.plain }
        }
)");
        const auto* catalog = CerdrApi::of(engine_.get())->catalog();
        QTRY_VERIFY(catalog->mod("bench"));
        CerdrApi::of(engine_.get())->link()->request("panel.open", {{"mod", "bench"}, {"workspace", current()}}, nullptr);
        QTRY_VERIFY(item("bench") && item("benchList")->height() > 100);
        QQuickItem *bench = item("bench"), *list = item("benchList");
        constexpr int kRows = 400, kRounds = 5;
        struct Case {
            QString name, item;  // item 是样式为列表中的一项写明的
            QList<double> create = {}, frame = {};  // 建立一项的微秒，滚动时一帧的毫秒
        };
        QImage picture(24, 24, QImage::Format_ARGB32);
        picture.fill(QColor("#224466"));
        QVERIFY(picture.save(config() + "/bench.png"));
        QList<Case> cases{{"直接写颜色", ""}, {"部件，没有样式", ""},
                          {"颜色和边框", "'fill': '#223344', 'border': 'accent', 'radius': 6, 'text': '#ffeedd'"},
                          {"渐变", "'fill': '#223344', 'fillTo': '#334455'"},
                          {"图片边框", "'image': 'bench.png', 'edges': 8"},
                          {"阴影", "'fill': '#223344', 'shadow': '#00000080', 'shadowSize': 6"}};
        const auto measure = [&](Case& c) {
            QElapsedTimer t;
            t.start();
            bench->setProperty("count", kRows);
            c.create << double(t.nsecsElapsed()) / 1e3 / kRows;
            bench->setProperty("count", 0);
            QTest::qWait(100);
            int frames = 0;
            t.start();
            while (t.elapsed() < 400) {
                list->setProperty("contentY", (++frames * 101) % 100000);  // 每帧换掉三项
                QEventLoop loop;
                const auto drawn = connect(win_, &QQuickWindow::frameSwapped, &loop, &QEventLoop::quit, Qt::QueuedConnection);
                QTimer::singleShot(200, &loop, &QEventLoop::quit);
                win_->update();
                loop.exec();
                disconnect(drawn);
            }
            c.frame << double(t.nsecsElapsed()) / 1e6 / frames;
        };
        for (int round = 0; round < kRounds; ++round)
            for (Case& c : cases) {
                const QString item = QString(c.item).replace('\'', '"');
                write("settings.json", "{ \"styles\": { \"controls\": { \"parts\": { \"item\": { " + item + " } } } } }");
                const QStringList names = QJsonDocument::fromJson("{" + item.toUtf8() + "}").object().keys();
                QVERIFY(QTest::qWaitFor([&] {
                    const QVariantMap now = catalog->part("", "item");
                    return now.isEmpty() == names.isEmpty() && std::ranges::all_of(names, [&](const QString& n) { return now.contains(n); });
                }));
                bench->setProperty("kind", c.name == cases[0].name ? 0 : 1);
                QTest::qWait(100);
                measure(c);
                if (round == 0) shot(qPrintable("list-speed-" + c.name));
            }
        const auto middle = [](QList<double> all) {
            std::ranges::sort(all);
            return all[all.size() / 2];
        };
        qInfo("%d×%d，看得见 %d 项", win_->width(), win_->height(), int(list->height() / 34));
        for (const Case& c : cases) qInfo("%s：建立一项 %.0f 微秒，滚动一帧 %.2f 毫秒", qPrintable(c.name), middle(c.create), middle(c.frame));
        write("settings.json", "{}");
        QMetaObject::invokeMethod(bench, "close");
        if (onBattery()) QSKIP("正在使用电池，处理器会降低速度，只记录结果，不判断是否合格");
        QVERIFY(middle(cases[1].create) < 1.8 * middle(cases[0].create));
        for (const Case& c : cases) QVERIFY2(middle(c.frame) < 16.7, qPrintable(c.name));
    }

    // 审阅中翻一页：一屏的行全部换掉。改动很多，每 40 行有一个文件的标题
    void reviewSpeed() {
        const QString repo = dir_.path() + "/repo";
        const auto git = [&](const QStringList& args) {
            QProcess p;
            p.setWorkingDirectory(repo);
            p.start("git", QStringList{"-c", "user.name=test", "-c", "user.email=test@example.com"} + args);
            return p.waitForFinished() && p.exitCode() == 0;
        };
        const auto fill = [&](const QString& word) {
            for (int f = 0; f < 40; ++f) {
                QString text;
                for (int i = 0; i < 20; ++i) text += QString("    %1 = check(%2, \"正在检查这个项目\")\n").arg(word).arg(i);
                write(QString("../repo/file%1.py").arg(f), text);
            }
        };
        QVERIFY(QDir().mkpath(repo));
        fill("before");
        QVERIFY(git({"init", "-q"}) && git({"add", "-A"}) && git({"commit", "-q", "-m", "一次提交"}));
        fill("after");
        CerdrApi::of(engine_.get())->call("diff.view", {{"repo", repo}});
        QTRY_VERIFY(item("changes") && item("changes")->property("count").toInt() > 1500);
        QTest::qWait(300);
        QQuickItem* list = item("changes");
        QList<double> times;
        for (int i = 0; i < 60; ++i) {
            QElapsedTimer t;
            t.start();
            list->setProperty("contentY", list->property("originY").toReal() + (1 + i * 7 % 50) * 600.0);
            QMetaObject::invokeMethod(list, "forceLayout");
            times << double(t.nsecsElapsed()) / 1e6;
            QTest::qWait(10);
        }
        shot("review-speed");
        std::ranges::sort(times);
        qInfo("审阅中翻一页（%d 行）：中间 %.1f 毫秒，最慢 %.1f 毫秒", int(list->height() / 20), times[times.size() / 2], times.last());
        write("settings.json", "{}");
        if (onBattery()) QSKIP("正在使用电池，处理器会降低速度，只记录结果，不判断是否合格");
        QVERIFY(times[times.size() / 2] < 50);
    }

    void panelSpeed() {
        installMod("quick", "\"area\": \"bottom\"", "Panel { Text { objectName: \"quick\"; text: \"ok\" } }\n");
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
