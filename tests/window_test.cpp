// 用真正的 server 和窗口界面测试：按键、输入法、画面、关闭窗口后继续运行、多个 agent。
// 设置 CERDR_SHOTS=<目录> 时保存截图。
#include <QClipboard>
#include <QDir>
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>

#include "terminal_view.h"

class WindowTest : public QObject {
    Q_OBJECT
    QTemporaryDir dir_;
    std::unique_ptr<QQmlApplicationEngine> engine_;
    QQuickWindow* win_ = nullptr;
    TerminalView* view_ = nullptr;  // 当前显示的终端
    Terminals* terminals_ = nullptr;

    static constexpr auto kCtrlShift = Qt::ControlModifier | Qt::ShiftModifier;

    static QString address(const TerminalInfo* t) { return t ? t->address() : QString(); }
    static QStringList addresses(const QList<TerminalInfo*>& list) {
        QStringList out;
        for (const TerminalInfo* t : list) out << t->address();
        return out;
    }
    QString current() const { return address(terminals_->current()); }
    QStringList order() const { return addresses(terminals_->order()); }
    QStringList waiting() const { return addresses(terminals_->waiting()); }
    TerminalInfo* info(const QString& term) const {
        static TerminalInfo none("", nullptr);
        for (TerminalInfo* t : terminals_->order())
            if (t->address() == term) return t;
        return &none;
    }
    QString closing() const { return address(win_->property("closing").value<TerminalInfo*>()); }
    void setClosing(TerminalInfo* t) { win_->setProperty("closing", QVariant::fromValue(t)); }
    // Repeater 创建的元素没有 QObject 上的父子关系，因此沿画面的层次查找
    QList<QQuickItem*> items(const QString& name, QQuickItem* from = nullptr) const {
        QList<QQuickItem*> found;
        for (QQuickItem* i : (from ? from : win_->contentItem())->childItems()) {
            if (i->objectName() == name) found << i;
            found << items(name, i);
        }
        return found;
    }
    QQuickItem* item(const QString& name) const { return items(name).value(0); }
    bool findView() {
        view_ = nullptr;
        for (QQuickItem* i : items("terminal"))
            if (auto* v = qobject_cast<TerminalView*>(i); v->isVisible() && v->term() == current()) view_ = v;
        return view_ && view_->hasActiveFocus();
    }
    // 运行一条命令，模拟 agent
    void run(const QString& command) {
        const QString before = current();
        terminals_->create({{"command", command}, {"cwd", "/"}});
        QTRY_VERIFY(current() != before && findView());
    }
    static QString report(const char* fields) {
        return QStringLiteral("printf '\\033]7501;%1\\007'; ").arg(fields);
    }

    void openWindow() {
        engine_ = std::make_unique<QQmlApplicationEngine>();
        engine_->setInitialProperties(
            {{"settings", QVariantMap{{"fontFamily", qEnvironmentVariable("CERDR_TEST_FONT")}}},
             {"cwd", QDir::currentPath()}});
        engine_->loadFromModule("Cerdr.Shell", "Main");
        QVERIFY(!engine_->rootObjects().isEmpty());
        win_ = qobject_cast<QQuickWindow*>(engine_->rootObjects().first());
        terminals_ = CerdrApi::of(engine_.get())->terminals();
        win_->requestActivate();
        QTRY_VERIFY(item("newAgent")->isVisible() || findView());
        if (current().isEmpty()) {
            shot("new");
            QTest::keyClick(win_, Qt::Key_T, kCtrlShift);
        }
        QTRY_VERIFY(findView());
    }
    void type(const QString& s) {
        for (const QChar c : s) {
            if (c.unicode() < 0x80) {
                QTest::keyClick(win_, c.toLatin1());
                continue;
            }
            QInputMethodEvent commit("", {});  // 中文由输入法提交，不是按键
            commit.setCommitString(c);
            QCoreApplication::sendEvent(view_, &commit);
        }
        QTest::keyClick(win_, Qt::Key_Return);
    }
    void shot(const char* name) {
        const QString d = qEnvironmentVariable("CERDR_SHOTS");
        if (!d.isEmpty()) win_->grabWindow().save(d + "/" + name + ".png");
    }
    // 失败时说明窗口和后台程序各自的情况
    QString state() const {
        const auto run = [](const QStringList& args) {
            QProcess p;
            p.start(QCoreApplication::applicationDirPath() + "/cerdr", args);
            p.waitForFinished(3000);
            return QString::fromUtf8(p.readAllStandardOutput() + p.readAllStandardError()).trimmed();
        };
        ServerLink* l = view_->link();
        return QStringLiteral("term=%1 grid=%2x%3 ready=%4 error=%5 problem=%6\nls: %7\nread: %8")
            .arg(view_->term()).arg(view_->columns()).arg(view_->rows()).arg(l && l->ready())
            .arg(l ? l->error() : "", win_->property("problem").toString(), run({"ls"}),
                 run({"read", view_->term()}));
    }
    bool shows(const QString& s) const { return view_->plainText().contains(s); }

private slots:
    void initTestCase() {
        qputenv("CERDR_DIR", dir_.path().toUtf8() + "/run");
        qputenv("SHELL", "/bin/sh");
        qputenv("PS1", "$ ");
        qputenv("ENV", "");
        qputenv("LC_ALL", "C.UTF-8");
        openWindow();
        if (QTest::currentTestFailed()) return;
        QTRY_VERIFY2(shows("$"), qPrintable(state()));
    }

    void typing() {
        type("echo Hello-$((40+2))");
        QTRY_VERIFY(shows("Hello-42"));
        type("echo 'A!@#[]{}|~'");
        QTRY_VERIFY(shows("\nA!@#[]{}|~"));
        type("echo waiting; sleep 30");
        QTRY_VERIFY(shows("\nwaiting"));
        QTest::qWait(200);  // 等 sleep 真正开始运行
        QTest::keyClick(win_, Qt::Key_C, Qt::ControlModifier);
        type("echo stopped");
        QTRY_VERIFY(shows("\nstopped"));
    }

    void chineseInput() {
        QInputMethodEvent composing("nihao", {});
        QCoreApplication::sendEvent(view_, &composing);
        shot("preedit");
        QInputMethodEvent commit("", {});
        commit.setCommitString("echo 你好，世界");
        QCoreApplication::sendEvent(view_, &commit);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(shows("\n你好，世界"));
    }

    void selectAndCopy() {
        type("clear; echo select-me please");
        QTRY_VERIFY(shows("\nselect-me please") || view_->plainText().startsWith("select-me please"));
        const int y = int(view_->plainText().left(view_->plainText().lastIndexOf("select-me")).count('\n'));
        const auto at = [&](int x) { return view_->mapToScene(view_->cellRect(x, y).center()).toPoint(); };
        QTest::mousePress(win_, Qt::LeftButton, {}, at(0));
        QTest::mouseMove(win_, at(4));
        QTest::mouseMove(win_, at(8));
        QTest::mouseRelease(win_, Qt::LeftButton, {}, at(8));
        QGuiApplication::clipboard()->clear();
        QTest::keyClick(win_, Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(QGuiApplication::clipboard()->text(), "select-me");
        shot("select");
        QGuiApplication::clipboard()->setText("echo pasted-text");
        QTest::keyClick(win_, Qt::Key_V, Qt::ControlModifier | Qt::ShiftModifier);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(shows("\npasted-text"));
    }

    void appearance() {
        type("clear; printf '\\033[1;31mbold red\\033[0m \\033[3;32mitalic\\033[0m \\033[7minverse\\033[0m "
             "\\033[4munder\\033[0m \\033[9mstrike\\033[0m \\033[2mfaint\\033[0m \\033[44m blue \\033[0m\\n'");
        QTRY_VERIFY(shows("faint  blue"));  // 等命令结束再输入，否则提前输入的字符会混入画面
        type("printf '\\342\\225\\255\\342\\224\\200\\342\\224\\200\\342\\224\\200\\342\\224\\200\\342\\225\\256\\n"
             "\\342\\224\\202\\344\\270\\255\\346\\226\\207\\342\\224\\202\\n"
             "\\342\\225\\260\\342\\224\\200\\342\\224\\200\\342\\224\\200\\342\\224\\200\\342\\225\\257\\n"
             "\\342\\226\\220\\342\\226\\233\\342\\226\\210\\342\\226\\210\\342\\226\\210\\342\\226\\234\\342\\226\\214\\n'");
        QTRY_VERIFY(shows("▐▛███▜▌"));
        QTRY_VERIFY(shows("│中文│"));
        QTest::qWait(100);
        shot("appearance");
        QVERIFY2(view_->plainText().startsWith("bold red"), qPrintable(view_->plainText()));
    }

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
        QVERIFY(n > 20);
        QVERIFY2(sum / n < 16.7, "平均每帧超过一次屏幕刷新的时间");
    }

    void keepsRunningWithoutWindow() {
        type("clear; sleep 1; echo finished-while-closed");
        const QString term = view_->term();
        engine_.reset();
        QTest::qWait(1300);
        openWindow();
        QTRY_VERIFY(shows("\nfinished-while-closed") || view_->plainText().startsWith("finished-while-closed"));
        QCOMPARE(view_->term(), term);
    }

    // 重画的内容必须留在终端里，不能跑到窗口的其它位置
    void redrawnInPlace() {
        const auto pixel = [&](int x, int y) {
            const QPointF p = view_->mapToScene(view_->cellRect(x, y).topLeft()) * win_->devicePixelRatio();
            return win_->grabWindow().pixelColor(p.toPoint());
        };
        // 第一行有底色，第二行是提示符和光标
        type("clear; printf '\\033[48;2;10;200;30m   \\033[0m\\n'");
        QTRY_VERIFY(view_->plainText().trimmed() == "$");
        QTRY_COMPARE(pixel(1, 0), QColor(10, 200, 30));
        QTest::mouseDClick(win_, Qt::LeftButton, {}, view_->mapToScene(view_->cellRect(0, 1).center()).toPoint());
        QTRY_VERIFY(pixel(0, 1) != view_->background());  // 选取范围
        shot("in-place");
        QTest::mouseClick(win_, Qt::LeftButton, {}, view_->mapToScene(view_->cellRect(9, 5).center()).toPoint());
        QTRY_COMPARE(pixel(0, 1), view_->background());
        const auto drawn = [&] { return pixel(2, 1) != view_->background(); };
        QTRY_VERIFY(drawn());
        setClosing(terminals_->current());  // 失去焦点，光标变为空心
        QTRY_VERIFY(!view_->hasActiveFocus());
        QVERIFY(drawn());
        setClosing(nullptr);
        QTRY_VERIFY(findView());
    }

    void restartAfterFailure() {
        run("echo broken; exit 7");
        const QString term = current();
        QTRY_COMPARE(info(term)->exitCode(), 7);
        QTRY_VERIFY(shows("broken"));
        shot("exited");
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(current() != term && !order().contains(term));
        QTRY_COMPARE(info(current())->exitCode(), 7);
        QTRY_VERIFY(findView());
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTRY_VERIFY2(order().size() == 1, qPrintable(state()));
        QTRY_VERIFY(findView());
    }

    void agents() {
        const QString shell = current();
        run(report("state=working:app=demo") + "echo agent-A; read x; " +
            report("state=blocked:kind=permission:app=demo:msg=cm0gLXJmIGJ1aWxk") + "read x");
        const QString a = current();
        run(report("state=working:app=demo") + "echo agent-B; read x; " + report("state=done:app=demo") + "read x");
        const QString b = current();
        QCOMPARE(order(), QStringList({shell, a, b}));
        QTRY_COMPARE(info(a)->state(), "working");

        // 两个 agent 在后台变化，用户正在看 shell
        const auto poke = [&](const QString& term) {
            view_->link()->send({{"t", "term.text"}, {"term", term}, {"text", "\n"}});
        };
        QTest::mouseClick(win_, Qt::LeftButton, {}, item("row-" + shell)->mapToScene({60, 15}).toPoint());
        QTRY_VERIFY(current() == shell && findView());
        poke(b);
        QTRY_COMPARE(waiting(), QStringList{b});
        poke(a);
        QTRY_COMPARE(waiting(), QStringList({a, b}));  // 等待许可比已完成更紧急
        QCOMPARE(order(), QStringList({a, b, shell}));
        QCOMPARE(info(a)->message(), "rm -rf build");
        QCOMPARE(current(), shell);  // 不打断用户
        QTRY_VERIFY(item("row-" + a)->y() == 0 && item("row-" + shell)->y() > item("row-" + b)->y());
        shot("agents");

        QTest::keyClick(win_, Qt::Key_J, kCtrlShift);
        QTRY_VERIFY(current() == a && findView());
        QTRY_VERIFY(shows("agent-A"));
        shot("waiting");
        QTest::keyClick(win_, Qt::Key_J, kCtrlShift);
        QTRY_VERIFY(current() == b && findView());
        QTRY_VERIFY(shows("agent-B"));
        QTRY_COMPARE(waiting(), QStringList{a});  // 看过之后不再提醒
        QTest::keyClick(win_, Qt::Key_Down, kCtrlShift);
        QTRY_VERIFY(current() != b && findView());

        // 关闭正在等待的 agent 要先确认
        terminals_->select(info(a));
        QTRY_VERIFY(findView());
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QCOMPARE(closing(), a);
        QTest::qWait(50);
        shot("closing");
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(findView());
        QVERIFY(order().contains(a));
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(!order().contains(a));
        QTRY_VERIFY(findView());

        terminals_->select(info(b));
        QTRY_VERIFY(findView());
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTRY_COMPARE(order(), QStringList{shell});
        QTRY_VERIFY(findView());
    }

    void renameAndCreate() {
        const QString shell = current();
        QTest::mouseDClick(win_, Qt::LeftButton, {}, item("row-" + shell)->mapToScene({60, 15}).toPoint());
        QTRY_VERIFY(win_->property("busy").toBool());
        type("main-shell");
        QTRY_COMPARE(info(shell)->name(), "main-shell");
        QTRY_VERIFY(findView());

        // 目录错误时留在新建界面并说明原因，改正后可以继续
        QTest::keyClick(win_, Qt::Key_N, kCtrlShift);
        QTRY_VERIFY(item("newAgent")->isVisible());
        item("folder")->setProperty("text", "/no/such/dir");
        QTest::keyClick(win_, Qt::Key_Up);  // 选择最后一项：终端
        shot("create");
        QTRY_COMPARE(item("row-" + shell)->y(), 0.0);  // 其它终端都已结束，移到最上面
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(item("newAgent")->property("problem").toString().contains("/no/such/dir"));
        item("folder")->setProperty("text", "/usr");
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(!item("newAgent")->isVisible() && current() != shell && findView());
        QTRY_COMPARE(info(current())->cwd(), "/usr");
        QTRY_VERIFY(shows("$"));
        type("exit");
        QTRY_VERIFY(current() == shell && findView());
    }

    // 手动检查其它程序的界面：设置 CERDR_TEST_COMMAND 和 CERDR_SHOTS 后查看截图
    void otherProgram() {
        const QString command = qEnvironmentVariable("CERDR_TEST_COMMAND");
        if (command.isEmpty()) QSKIP("没有设置 CERDR_TEST_COMMAND");
        type("clear; cd " + QDir::currentPath() + " && " + command);
        QTest::qWait(qEnvironmentVariableIntValue("CERDR_TEST_WAIT"));
        shot("program");
        view_->window()->resize(700, 500);
        QTest::qWait(1200);
        shot("program-small");
    }

    void cleanupTestCase() {
        engine_.reset();
        QProcess::execute(QCoreApplication::applicationDirPath() + "/cerdr", {"stop"});
    }
};

QTEST_MAIN(WindowTest)
#include "window_test.moc"
