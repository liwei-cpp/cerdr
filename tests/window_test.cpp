// 用真正的 server 和窗口界面测试：按键、输入法、画面、关闭窗口后继续运行、多个 agent、mod。
// 设置 CERDR_SHOTS=<目录> 时保存截图。
#include <QClipboard>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPointer>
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
    QPointer<TerminalView> view_;  // 当前显示的终端，关闭后自动变为空
    Workspaces* workspaces_ = nullptr;

    static constexpr auto kCtrlShift = Qt::ControlModifier | Qt::ShiftModifier;

    // 工作区用编号表示
    static QString idOf(const WorkspaceInfo* w) { return w ? w->id() : QString(); }
    static QStringList idsOf(const QList<WorkspaceInfo*>& list) {
        QStringList out;
        for (const WorkspaceInfo* w : list) out << w->id();
        return out;
    }
    QString current() const { return idOf(workspaces_->current()); }
    QStringList order() const { return idsOf(workspaces_->order()); }
    QStringList waiting() const { return idsOf(workspaces_->waiting()); }
    WorkspaceInfo* workspace(const QString& id) const {
        for (WorkspaceInfo* w : workspaces_->order())
            if (w->id() == id) return w;
        return nullptr;
    }
    // 工作区中的终端
    TerminalInfo* info(const QString& id) const {
        static TerminalInfo none("", nullptr);
        const WorkspaceInfo* w = workspace(id);
        return w && w->terminal() ? w->terminal() : &none;
    }
    QString closing() const {
        return idOf(qobject_cast<WorkspaceInfo*>(win_->property("closing").value<QObject*>()));
    }
    void setClosing(WorkspaceInfo* w) { win_->setProperty("closing", QVariant::fromValue<QObject*>(w)); }
    QString problem() const { return win_->property("problem").toString(); }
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
            if (auto* v = qobject_cast<TerminalView*>(i); v->isVisible() && v->term() == info(current())->address()) view_ = v;
        return view_ && view_->hasActiveFocus();
    }
    // 运行一条命令，模拟 agent
    void run(const QString& command) {
        const QString before = current();
        workspaces_->create({{"command", command}, {"folder", "/"}});
        QTRY_VERIFY(current() != before && findView());
    }
    static QString report(const char* fields) {
        return QStringLiteral("printf '\\033]7501;%1\\007'; ").arg(fields);
    }

    void openWindow(bool safe = false) {
        engine_ = std::make_unique<QQmlApplicationEngine>();
        engine_->setInitialProperties({{"safe", safe}, {"folder", QDir::currentPath()}});
        engine_->loadFromModule("Cerdr.Shell", "Main");
        QVERIFY(!engine_->rootObjects().isEmpty());
        win_ = qobject_cast<QQuickWindow*>(engine_->rootObjects().first());
        workspaces_ = CerdrApi::of(engine_.get())->workspaces();
        win_->requestActivate();
        QTRY_VERIFY(item("newWorkspace") || findView());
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
    static bool onBattery() {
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
    // 列表中各组的标题，从上到下
    QStringList headings() const {
        QList<QQuickItem*> found = items("group");
        std::ranges::sort(found, {}, [](const QQuickItem* i) { return i->y(); });
        QStringList out;
        for (const QQuickItem* i : found) out << i->property("text").toString();
        return out;
    }
    QString config() const { return dir_.path() + "/config"; }
    void write(const QString& path, const QString& content) const {
        const QString full = config() + '/' + path;
        QDir().mkpath(QFileInfo(full).path());
        QFile f(full);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(content.toUtf8());
    }
    void installMod(const QString& id, const QString& fields, const QString& qml) const {
        write("mods/" + id + "/Main.qml", "import QtQuick\nimport Cerdr\n" + qml);
        write("mods/" + id + "/mod.json",
              QStringLiteral("{\"id\": \"%1\", \"title\": \"%1\", \"main\": \"Main.qml\", %2}").arg(id, fields));
    }
    // 在当前工作区中打开面板。3.3 之后改为点击工具栏
    void openPanel(const QJsonObject& what) {
        QJsonObject p = what;
        p["workspace"] = current();
        QString error = "没有应答";
        CerdrApi::of(engine_.get())->link()->request("panel.open", p, [&](const QJsonObject&, const QString& e) { error = e; });
        QTRY_COMPARE(error, QString());
    }
    QString textOf(const char* name) const {
        const QQuickItem* i = item(name);
        return i && i->isVisible() ? i->property("text").toString() : QString();
    }
    // 失败时说明窗口和后台程序各自的情况
    QString state() const {
        const auto run = [](const QStringList& args) {
            QProcess p;
            p.start(QCoreApplication::applicationDirPath() + "/cerdr", args);
            p.waitForFinished(3000);
            return QString::fromUtf8(p.readAllStandardOutput() + p.readAllStandardError()).trimmed();
        };
        if (!view_) return "没有终端\nls: " + run({"ls"});
        ServerLink* l = view_->link();
        return QStringLiteral("term=%1 grid=%2x%3 ready=%4 error=%5 problem=%6\nls: %7\nread: %8")
            .arg(view_->term()).arg(view_->columns()).arg(view_->rows()).arg(l && l->ready())
            .arg(l ? l->error() : "", problem(), run({"ls"}),
                 run({"read", view_->term()}));
    }
    bool shows(const QString& s) const { return view_ && view_->plainText().contains(s); }

private slots:
    void initTestCase() {
        qputenv("CERDR_DIR", dir_.path().toUtf8() + "/run");
        qputenv("CERDR_CONFIG_DIR", config().toUtf8());
        qputenv("CERDR_STATE_DIR", dir_.path().toUtf8() + "/state");
        if (const QString font = qEnvironmentVariable("CERDR_TEST_FONT"); !font.isEmpty())
            write("settings.json", "{\"fontFamily\": \"" + font + "\"}");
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
        if (onBattery()) QSKIP("正在使用电池，处理器会降低速度，只记录结果，不判断是否合格");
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
        setClosing(workspaces_->current());  // 失去焦点，光标变为空心
        QTRY_VERIFY(!view_->hasActiveFocus());
        QVERIFY(drawn());
        setClosing(nullptr);
        QTRY_VERIFY(findView());
    }

    void restartAfterFailure() {
        run("echo broken; exit 7");
        const QString broken = current(), term = info(broken)->address();
        QTRY_COMPARE(info(broken)->exitCode(), 7);
        QTRY_VERIFY(shows("broken"));
        shot("exited");
        QTest::keyClick(win_, Qt::Key_Return);
        // 在原来的面板里用新的终端运行，旧的不再保留
        QTRY_VERIFY(info(broken)->address() != term);
        QTRY_VERIFY(!CerdrApi::of(engine_.get())->terminals()->find(term));
        QCOMPARE(current(), broken);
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
        const auto poke = [&](const QString& id) {
            view_->link()->send({{"t", "term.text"}, {"term", info(id)->address()}, {"text", "\n"}});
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
        // 两个等待处理的在最上面，其余的在自己项目的标题下面
        QTRY_COMPARE(headings(), QStringList({"等你处理", "cerdr"}));
        QTRY_VERIFY(item("row-" + a)->y() < item("row-" + b)->y() && item("row-" + b)->y() < item("row-" + shell)->y());
        QTest::qWait(200);  // 等移动的动画结束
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
        workspaces_->select(workspace(a));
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

        workspaces_->select(workspace(b));
        QTRY_VERIFY(findView());
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTRY_COMPARE(order(), QStringList{shell});
        QTRY_VERIFY(findView());
    }

    void renameAndCreate() {
        const QString shell = current();
        QTest::mouseDClick(win_, Qt::LeftButton, {}, item("row-" + shell)->mapToScene({60, 15}).toPoint());
        QTRY_VERIFY(!view_->hasActiveFocus());
        type("main-shell");
        QTRY_COMPARE(workspace(shell)->name(), "main-shell");
        QTRY_VERIFY(findView());

        // 不需要指定目录：在当前终端所在的目录中新建，直接按数字选择程序
        QTRY_VERIFY(shows("$"));
        type("cd /usr/share");
        QTRY_COMPARE(info(shell)->cwd(), "/usr/share");
        QTest::keyClick(win_, Qt::Key_N, kCtrlShift);
        QTRY_VERIFY(item("newWorkspace"));
        QTRY_VERIFY(!view_->hasActiveFocus());
        QCOMPARE(textOf("place"), "在 /usr/share");
        QTest::qWait(50);
        shot("create");
        QTest::keyClick(win_, Qt::Key_2);
        QTRY_VERIFY(!item("newWorkspace") && current() != shell && findView());
        QTRY_COMPARE(info(current())->cwd(), "/usr/share");
        QTRY_VERIFY(shows("$"));
        type("exit");
        QTRY_VERIFY(current() == shell && findView());

        // 修改目录：有错误时说明原因，改正后可以继续；Esc 先回到菜单，再关闭
        QTest::keyClick(win_, Qt::Key_N, kCtrlShift);
        QTRY_VERIFY(item("newWorkspace") && !view_->hasActiveFocus());
        QTest::keyClick(win_, Qt::Key_Up);  // 选择最后一项：终端
        QTest::keyClick(win_, Qt::Key_Tab);
        QTRY_VERIFY(item("folder")->hasActiveFocus());
        QCOMPARE(item("folder")->property("text").toString(), "/usr/share");
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("folder")->isVisible() && !item("folder")->hasActiveFocus());
        QTest::keyClick(win_, Qt::Key_Tab);
        QTRY_VERIFY(item("folder")->hasActiveFocus());
        item("folder")->setProperty("text", "/no/such/dir");
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(item("newWorkspace")->property("problem").toString().contains("/no/such/dir"));
        QTest::qWait(50);
        shot("create-folder");
        item("folder")->setProperty("text", "/usr");
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(!item("newWorkspace") && current() != shell && findView());
        QTRY_COMPARE(info(current())->cwd(), "/usr");
        QTRY_VERIFY(shows("$"));
        type("exit");
        QTRY_VERIFY(current() == shell && findView());
        QTest::keyClick(win_, Qt::Key_N, kCtrlShift);
        QTRY_VERIFY(item("newWorkspace") && !view_->hasActiveFocus());
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("newWorkspace") && findView());
    }

    // 同一项目的终端排在一起，跟随终端当前所在的目录
    void projects() {
        const QString shell = current(), base = QFileInfo(dir_.path()).canonicalFilePath() + "/code";
        for (const char* repo : {"/web/app", "/old/app"}) {
            QVERIFY(QDir().mkpath(base + repo + "/.git") && QDir().mkpath(base + repo + "/src"));
            QFile head(base + repo + "/.git/HEAD");
            QVERIFY(head.open(QIODevice::WriteOnly));
            head.write("ref: refs/heads/main\n");
        }
        const auto open = [&](const QString& folder) {
            const QString before = current();
            workspaces_->create({{"folder", folder}});
            QTRY_VERIFY(current() != before && findView());
            QTRY_VERIFY(shows("$"));
        };
        type("cd /");
        QTRY_COMPARE(headings(), QStringList{"/"});
        open(base + "/web/app");
        const QString app = current();
        QTRY_COMPARE(headings(), QStringList({"/", "app"}));
        open("/");
        const QString moved = current();
        QTRY_COMPARE(order(), QStringList({shell, moved, app}));
        QTRY_VERIFY(item("row-" + moved)->y() < item("row-" + app)->y());

        // 进入项目的子目录后，移到那个项目的组
        type("cd " + base + "/web/app/src");
        QTRY_COMPARE(order(), QStringList({shell, app, moved}));
        QCOMPARE(workspace(moved)->project(), base + "/web/app");
        QTRY_COMPARE(headings(), QStringList({"/", "app"}));
        QTest::keyClick(win_, Qt::Key_Up, kCtrlShift);  // 切换的顺序与看到的一致
        QTRY_VERIFY(current() == app && findView());

        open(base + "/old/app");  // 名字相同的两个项目，加上所在的目录来区分
        const QString old = current();
        QTRY_COMPARE(headings(), QStringList({"/", "web/app", "old/app"}));
        QTest::qWait(150);
        shot("projects");
        for (const QString& id : {old, moved, app}) {
            workspaces_->select(workspace(id));
            QTRY_VERIFY(findView());
            type("exit");
            QTRY_VERIFY(!order().contains(id));
        }
        QTRY_VERIFY(current() == shell && findView());
        QCOMPARE(headings(), QStringList{"/"});
    }

    // 换掉自带的列表，改坏，修好，再卸载
    void replaceList() {
        const QString shell = current();
        const auto list = [](const QString& text) {
            return QStringLiteral("Panel { Text { objectName: \"mine\"; text: \"%1 \" + Cerdr.workspaces.count } }\n").arg(text);
        };
        const QString fields = "\"provides\": [\"workspace.list\"], \"scope\": \"window\"";
        QVERIFY(item("row-" + shell));
        installMod("my-list", fields, "Panel {\n  oops\n}\n");  // 第一次就有错误，继续用自带的
        QTRY_VERIFY2(problem().contains("my-list") && problem().contains("Main.qml 第"), qPrintable(problem()));
        QVERIFY(item("row-" + shell));
        shot("mod-error");

        installMod("my-list", fields, list("version-1"));
        QTRY_COMPARE(textOf("mine"), "version-1 1");
        QCOMPARE(problem(), QString());  // 改好后不再提示
        QVERIFY(!item("row-" + shell));
        QTRY_VERIFY(findView());  // 焦点仍在终端里
        shot("mod-list");

        installMod("my-list", fields, "Panel { nonsense: 1 }\n");
        QTRY_VERIFY2(problem().contains("nonsense"), qPrintable(problem()));
        QCOMPARE(textOf("mine"), "version-1 1");  // 保留上一个可用版本
        installMod("my-list", fields, list("version-2"));
        QTRY_COMPARE(textOf("mine"), "version-2 1");
        type("echo still-here");
        QTRY_VERIFY(shows("\nstill-here"));

        engine_.reset();  // 安全模式只使用自带的
        openWindow(true);
        QTRY_VERIFY(item("row-" + shell));
        QVERIFY(!item("mine") && win_->title().contains("安全模式"));
        engine_.reset();
        openWindow();
        QTRY_COMPARE(textOf("mine"), "version-2 1");

        // 随项目提供的示例能够使用
        QVERIFY(QDir(config() + "/mods/my-list").removeRecursively());
        for (const char* name : {"Main.qml", "mod.json"}) {
            QFile f(QStringLiteral(CERDR_EXAMPLES "/mods/compact-list/") + name);
            QVERIFY(f.open(QIODevice::ReadOnly));
            write(QStringLiteral("mods/compact-list/") + name, QString::fromUtf8(f.readAll()));
        }
        QTRY_VERIFY(item("compact-" + shell));
        QCOMPARE(problem(), QString());
        shot("example-list");
        QVERIFY(QDir(config() + "/mods/compact-list").removeRecursively());
        QTRY_VERIFY(item("row-" + shell) && !item("compact-" + shell));
        QTRY_VERIFY(findView());
        QCOMPARE(current(), shell);
    }

    // 工作区中的其它面板：键盘焦点、切换、重新打开窗口、终端结束以后
    void panels() {
        const QString shell = current();
        installMod("my-notes", "\"placement\": \"right\"",
                   "Panel {\n"
                   "  id: panel\n"
                   "  focusItem: edit\n"
                   "  dirty: edit.text !== \"\"\n"
                   "  Component.onCompleted: if (savedState) edit.text = savedState.text\n"
                   "  TextInput {\n"
                   "    id: edit\n"
                   "    objectName: \"notes\"\n"
                   "    anchors { fill: parent; margins: 8 }\n"
                   "    color: Cerdr.theme.text\n"
                   "    onTextEdited: panel.savedState = { text: text }\n"
                   "  }\n"
                   "}\n");
        QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod("my-notes"));
        run("printf agent-C; read x");
        const QString agent = current();
        const int wide = view_->columns();
        openPanel({{"mod", "my-notes"}});
        QTRY_VERIFY(item("notes"));
        QTRY_VERIFY(view_->columns() < wide);  // 让出了右侧
        QVERIFY(findView());
        QTest::mouseClick(win_, Qt::LeftButton, {}, item("notes")->mapToScene({20, 10}).toPoint());
        QTRY_VERIFY(item("notes")->hasActiveFocus());
        for (const char c : QByteArray("draft")) QTest::keyClick(win_, c);
        QTRY_COMPARE(textOf("notes"), "draft");
        QVERIFY(!shows("draft"));
        shot("panels");

        workspaces_->select(workspace(shell));
        QTRY_VERIFY(findView());
        QCOMPARE(textOf("notes"), QString());
        workspaces_->select(workspace(agent));
        QTRY_VERIFY(item("notes")->hasActiveFocus());  // 焦点也与离开时一致
        QCOMPARE(textOf("notes"), "draft");

        QTest::qWait(400);  // 等状态保存
        engine_.reset();
        openWindow();
        QTRY_COMPARE(current(), agent);
        QTRY_COMPARE(textOf("notes"), "draft");

        // agent 结束后面板仍在，关闭它之后工作区消失
        view_->link()->send({{"t", "term.text"}, {"term", info(agent)->address()}, {"text", "\n"}});
        QTRY_VERIFY(workspace(agent) && !workspace(agent)->terminal());
        QCOMPARE(textOf("notes"), "draft");
        QTRY_VERIFY(item("notes")->hasActiveFocus());
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTRY_COMPARE(closing(), agent);  // 有未提交的内容，先确认
        QTRY_VERIFY(!item("notes")->hasActiveFocus());
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_COMPARE(order(), QStringList{shell});
        QTRY_VERIFY(findView());
    }

    // 同一个工作区里的两个终端，输入只进入有焦点的那个
    void twoTerminals() {
        openPanel({{"function", "terminal.open"}});
        QTRY_COMPARE(workspaces_->current()->terminals().size(), 2);
        QList<TerminalView*> views;
        for (QQuickItem* i : items("terminal"))
            if (auto* v = qobject_cast<TerminalView*>(i); v->isVisible()) views << v;
        QCOMPARE(views.size(), 2);
        QTRY_VERIFY(views[0]->plainText().contains("$") && views[1]->plainText().contains("$"));
        for (TerminalView* v : views) {
            QTest::mouseClick(win_, Qt::LeftButton, {}, v->mapToScene({50, 200}).toPoint());
            QTRY_VERIFY(v->hasActiveFocus());
            view_ = v;
            type("echo only-" + v->term().section('/', -1) + " 中文");
            QTRY_VERIFY(shows("\nonly-" + v->term().section('/', -1) + " 中文"));
        }
        QVERIFY(!views[0]->plainText().contains("only-" + views[1]->term().section('/', -1) + ' '));
        QVERIFY(!views[1]->plainText().contains("only-" + views[0]->term().section('/', -1) + ' '));
        shot("two-terminals");
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);  // 只关闭有焦点的面板
        QTRY_COMPARE(workspaces_->current()->terminals().size(), 1);
        QTRY_VERIFY(findView());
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

    // 更新程序后，之前启动的后台程序仍在运行：说明原因，换成新的以后按回车就能连接
    void oldServer() {
        engine_.reset();
        const QByteArray real = qgetenv("CERDR_DIR");
        QTemporaryDir other;
        qputenv("CERDR_DIR", other.path().toUtf8());
        QLocalServer old;
        QVERIFY(old.listen(other.path() + "/server.sock"));
        connect(&old, &QLocalServer::newConnection, &old, [&] {
            old.nextPendingConnection()->write("{\"t\":\"hello\",\"protocol\":1,\"caps\":[\"term\",\"status\"]}\n");
        });
        engine_ = std::make_unique<QQmlApplicationEngine>();
        engine_->loadFromModule("Cerdr.Shell", "Main");
        win_ = qobject_cast<QQuickWindow*>(engine_->rootObjects().value(0));
        QVERIFY(win_);
        win_->requestActivate();
        const ServerLink* link = CerdrApi::of(engine_.get())->link();
        QTRY_VERIFY(link->error().contains("旧版本"));
        shot("old-server");
        qputenv("CERDR_DIR", real);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(link->ready() && link->error().isEmpty());
        workspaces_ = CerdrApi::of(engine_.get())->workspaces();
        QTRY_VERIFY(findView());
    }

    // 自带的 mod 与用户的 mod 一样，只能使用公开接口
    void onlyPublicInterface() {
        const QString dir = QCoreApplication::applicationDirPath() + "/../share/cerdr/mods";
        QDirIterator files(dir, {"*.qml", "*.mjs", "*.js"}, QDir::Files, QDirIterator::Subdirectories);
        int n = 0;
        while (files.hasNext()) {
            QFile f(files.next());
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QStringList lines = QString::fromUtf8(f.readAll()).split('\n');
            for (const QString& line : lines)
                if (line.startsWith("import ")) {
                    const QString what = line.section(' ', 1, 1);
                    QVERIFY2(what == "Cerdr" || what.startsWith("QtQuick") || what.startsWith('"'),
                             qPrintable(f.fileName() + "：" + line));
                }
            ++n;
        }
        QVERIFY(n >= 3);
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
