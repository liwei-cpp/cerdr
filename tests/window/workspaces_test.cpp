// 工作区和列表：多个 agent、改名、按项目分组、同一个工作区里的多个终端。
#include "window_test.h"

class WorkspacesTest : public WindowTest {
    Q_OBJECT
private slots:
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
        QTest::keyClick(win_, Qt::Key_1);
        QTRY_VERIFY(!item("newWorkspace") && current() != shell && findView());
        QTRY_COMPARE(info(current())->cwd(), "/usr/share");
        QTRY_VERIFY(shows("$"));
        type("exit");
        QTRY_VERIFY(current() == shell && findView());

        // 修改目录：有错误时说明原因，改正后可以继续；Esc 先回到菜单，再关闭
        QTest::keyClick(win_, Qt::Key_N, kCtrlShift);
        QTRY_VERIFY(item("newWorkspace") && !view_->hasActiveFocus());
        QTest::keyClick(win_, Qt::Key_Up);  // 最后两项是“更多…”和终端
        QTest::keyClick(win_, Qt::Key_Up);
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
        QTRY_COMPARE(workspace(moved)->project(), base + "/web/app");  // 由工作线程读取，稍后才有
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
};

QTEST_MAIN(WorkspacesTest)
#include "workspaces_test.moc"
