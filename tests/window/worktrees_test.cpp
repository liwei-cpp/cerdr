// git worktree：从新建菜单和列表的右键菜单中新建。
#include "window_test.h"

class WorktreesTest : public WindowTest {
    Q_OBJECT

    QString repo_;

    void git(const QStringList& args) const {
        QProcess p;
        p.setWorkingDirectory(repo_);
        p.start("git", QStringList{"-c", "user.name=test", "-c", "user.email=test@example.com"} + args);
        QVERIFY(p.waitForFinished() && p.exitCode() == 0);
    }
    // 菜单中的“新的 worktree”能不能选
    bool offered() const { return item("newWorktree") && item("newWorktree")->isVisible(); }
    bool typingIn(const QString& name) const {
        for (QQuickItem* i = win_->activeFocusItem(); i; i = i->parentItem())
            if (i->objectName() == name) return true;
        return false;
    }
    void fill(const QString& text) {  // 不按回车
        for (const QChar c : text) QTest::keyClick(win_, c.toLatin1());
    }
    void openMenu() {
        QTRY_VERIFY(findView());
        QTest::keyClick(win_, Qt::Key_N, kCtrlShift);
        QTRY_VERIFY(item("newWorkspace") && !view_->hasActiveFocus());
    }
    void rightClick(const QPoint& at) {
        QTest::mouseClick(win_, Qt::RightButton, {}, at);
        QTRY_VERIFY(item("workspaceMenu") && item("workspaceMenu")->isVisible());
        // 等各项排好位置
        QTRY_VERIFY(!items("menuItem").isEmpty() && items("menuItem").last()->y() == 28 * (items("menuItem").size() - 1));
    }
    QPoint rowOf(const QString& id) const { return item("row-" + id)->mapToScene({60, 15}).toPoint(); }
    QPoint choice(int index) const { return items("menuItem").value(index)->mapToScene({20, 14}).toPoint(); }

private slots:
    void fromNewMenu() {
        repo_ = dir_.path() + "/app";
        QVERIFY(QDir().mkpath(repo_ + "/src"));
        git({"init", "-q", "-b", "main"});
        write("../app/src/a.txt", "a\n");
        git({"add", "-A"});
        git({"commit", "-q", "-m", "1"});
        write("../app/src/a.txt", "b\n");

        const QString shell = current();
        QTRY_VERIFY(findView() && shows("$"));
        // 不在 git 仓库中时没有这个选项
        type("cd /usr/share");
        QTRY_COMPARE(info(shell)->cwd(), "/usr/share");
        openMenu();
        QTest::qWait(400);
        QVERIFY(!offered());
        QTest::keyClick(win_, Qt::Key_W);
        QVERIFY(!typingIn("branch"));
        // 换成仓库中的目录以后就有了，用鼠标选择
        QTest::keyClick(win_, Qt::Key_Tab);
        QTRY_VERIFY(typingIn("folder"));
        fill(repo_);
        QTRY_VERIFY(offered());
        click("newWorktree");
        QTRY_VERIFY(typingIn("branch"));
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(typingIn("folder"));
        QTest::keyClick(win_, Qt::Key_Escape);
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("newWorkspace") && findView());

        type("cd " + repo_ + "/src");
        QTRY_COMPARE(info(shell)->branch(), "main");
        openMenu();
        QTRY_VERIFY(offered());
        shot("worktree-offered");
        QTest::keyClick(win_, Qt::Key_W);
        QTRY_VERIFY(typingIn("branch"));
        QTRY_COMPARE(textOf("worktreeNote"), "从 main 现在的提交开始。1 处还没有提交的改动不会带过去。");
        QTest::qWait(50);
        shot("worktree-chosen");
        // 出错时说明原因，可以直接改正
        fill("main");
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(item("newWorkspace")->property("problem").toString().startsWith("分支 main 已经在 "));
        QVERIFY(typingIn("branch"));
        QTest::qWait(50);
        shot("worktree-problem");
        QTest::keyClick(win_, Qt::Key_A, Qt::ControlModifier);
        fill("login");
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(!item("newWorkspace") && current() != shell && findView());
        QTRY_COMPARE(info(current())->branch(), "login");
        QVERIFY2(info(current())->cwd().endsWith("/worktrees/app/login/src"), qPrintable(info(current())->cwd()));
        QCOMPARE(workspace(current())->project(), repo_);
        QCOMPARE(info(shell)->branch(), "main");
        QTest::qWait(200);
        shot("worktree-created");
        workspaces_->closeNow(workspace(current()));
        QTRY_VERIFY(current() == shell && findView());

        // 等待期间关掉了菜单，没有成功时仍然提示
        openMenu();
        QTRY_VERIFY(offered());
        QTest::keyClick(win_, Qt::Key_W);
        fill("main");
        QTest::keyClick(win_, Qt::Key_Return);
        QMetaObject::invokeMethod(item("newWorkspace"), "close");
        QTRY_VERIFY2(problem().startsWith("分支 main 已经在 "), qPrintable(problem()));
        QTRY_VERIFY(!item("newWorkspace"));
        click("notice");
        QTRY_VERIFY(findView());
    }

    void fromList() {
        const QString shell = current();
        QTRY_COMPARE(info(shell)->branch(), "main");
        run("sleep 60");
        const QString other = current();
        QVERIFY(other != shell);

        // 只打开菜单，不转到那个工作区；Esc 和点击别处都是关闭
        rightClick(rowOf(shell));
        QTest::qWait(50);
        shot("context-menu");
        QCOMPARE(items("menuItem").size(), 3);
        QCOMPARE(current(), other);
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("workspaceMenu")->isVisible() && findView());
        rightClick(rowOf(shell));
        QTest::mouseClick(win_, Qt::LeftButton, {}, item("workspaceMenu")->mapToScene({10, item("workspaceMenu")->height() - 100}).toPoint());
        QTRY_VERIFY(!item("workspaceMenu")->isVisible() && findView());
        rightClick(rowOf(shell));
        QTest::mouseClick(win_, Qt::LeftButton, {}, view_->mapToScene({100, 100}).toPoint());
        QTRY_VERIFY(!item("workspaceMenu")->isVisible() && findView());
        QCOMPARE(current(), other);

        rightClick(rowOf(shell));
        QTest::mouseClick(win_, Qt::LeftButton, {}, choice(1));
        QTRY_VERIFY(!item("workspaceMenu")->isVisible() && !view_->hasActiveFocus());
        type("main-shell");
        QTRY_COMPARE(workspace(shell)->name(), "main-shell");
        QTRY_VERIFY(findView());

        // 用键盘选择：已经切换到新的 worktree，按回车就新建，名字是自动取的
        rightClick(rowOf(shell));
        QTest::keyClick(win_, Qt::Key_Down);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(typingIn("branch"));
        QCOMPARE(textOf("place"), "在 " + repo_ + "/src");
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(!item("newWorkspace") && current() != other && findView());
        QTRY_COMPARE(info(current())->branch(), "work-1");

        // 右键点击项目的标题：从主仓库新建
        QQuickItem* heading = nullptr;
        for (QQuickItem* i : items("group"))
            if (i->property("text").toString() == "app") heading = i;
        QVERIFY(heading);
        rightClick(heading->mapToScene({10, 8}).toPoint());
        QCOMPARE(items("menuItem").size(), 1);
        QTest::mouseClick(win_, Qt::LeftButton, {}, choice(0));
        QTRY_VERIFY(typingIn("branch"));
        QCOMPARE(textOf("place"), "在 " + repo_);
        QTest::keyClick(win_, Qt::Key_Escape);
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("newWorkspace") && findView());

        // 右键选择关闭：其中有程序在运行，仍然先确认
        rightClick(rowOf(other));
        QTest::mouseClick(win_, Qt::LeftButton, {}, choice(items("menuItem").size() - 1));
        QTRY_COMPARE(closing(), other);
        agree();
        QTRY_VERIFY(!order().contains(other));
    }
};

CERDR_TEST_MAIN(WorktreesTest)
#include "worktrees_test.moc"
