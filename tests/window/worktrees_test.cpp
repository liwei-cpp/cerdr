// git worktree：从新建菜单和列表的右键菜单中新建，关闭工作区时一起删除，以及管理一个项目的全部。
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
    // 新建一个工作区，在新的 worktree 中，返回 worktree 的目录
    QString create(const QString& branch) {
        const QString before = current();
        workspaces_->create({{"folder", repo_}, {"worktree", QVariantMap{{"branch", branch}}}});
        [&] { QTRY_VERIFY(current() != before && findView() && info(current())->branch() == branch); }();
        return info(current())->cwd();
    }
    QString lineOf(const QString& name) const {  // 列表中的说明
        const auto found = items("worktreeState", item("worktree-" + name));
        return found.isEmpty() ? QString() : found.first()->property("text").toString();
    }
    void askToClose() {
        QTRY_VERIFY(findView());
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTRY_COMPARE(closing(), current());
        QTRY_VERIFY(item("question")->isVisible() && !lineOf("one").isEmpty());
    }
    QString agreeText() const { return item("question-agree")->property("text").toString(); }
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
        QCOMPARE(items("menuItem").size(), 4);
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
        QTest::mouseClick(win_, Qt::LeftButton, {}, choice(2));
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
        QCOMPARE(items("menuItem").size(), 2);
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

    // 关闭工作区时列出用过的 worktree，由用户选择一起删除哪些
    void closeTogether() {
        const QString shell = current();
        // 没有会丢失的内容：默认选中。再按一次关闭的快捷键就是同意
        QString one = create("one");
        QVERIFY(QFile::exists(one + "/src/a.txt"));
        askToClose();
        QTest::qWait(50);
        shot("close-worktree");
        QCOMPARE(lineOf("one"), "没有会丢失的内容");
        QCOMPARE(agreeText(), "关闭并删除 1 个");
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTRY_VERIFY(!QDir(one).exists());
        QTRY_VERIFY(current() == shell || findView());
        QVERIFY2(problem().isEmpty(), qPrintable(problem()));

        // 有还没有提交的改动：默认不选，选中时说明会丢失
        one = create("one");
        write("../state/worktrees/app/one/new.txt", "x");
        const QString id = current();
        askToClose();
        QCOMPARE(lineOf("one"), "1 处还没有提交的改动");
        QCOMPARE(agreeText(), "关闭");
        click("worktree-one");
        QCOMPARE(lineOf("one"), "会丢失 1 处还没有提交的改动");
        QCOMPARE(agreeText(), "关闭并删除 1 个");
        QTest::qWait(50);
        shot("close-losing");
        // 用键盘也可以选择
        QTest::keyClick(win_, Qt::Key_Down);
        QTest::keyClick(win_, Qt::Key_Space);
        QCOMPARE(agreeText(), "关闭");
        QTest::keyClick(win_, Qt::Key_Space);
        QCOMPARE(agreeText(), "关闭并删除 1 个");
        // 取消以后什么都没有发生，选中的内容也不会带给下一次关闭
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(question().isEmpty() && findView());
        QVERIFY(order().contains(id));
        workspaces_->create({{"folder", repo_}});
        QTRY_VERIFY(current() != id && findView());
        const QString plain = current();
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);  // 没有用过 worktree，直接关闭
        QTRY_VERIFY(!order().contains(plain));
        QTest::qWait(300);
        QVERIFY(QFile::exists(one + "/new.txt"));
        // 不选择时，关闭以后留着
        workspaces_->select(workspace(id));
        askToClose();
        QCOMPARE(agreeText(), "关闭");
        agree();
        QTRY_VERIFY(!order().contains(id));
        QTest::qWait(300);
        QVERIFY(QFile::exists(one + "/new.txt"));
        QTRY_VERIFY(findView());
    }

    // 查看得很慢时先显示对话框，不必等
    void slowToLook() {
        const QString path = create("slow"), id = current();
        // 文件的时间变了，git status 要重新读取内容，这时运行过滤器
        git({"config", "filter.slow.clean", "sleep 0.9; cat"});
        write("../app/.git/info/attributes", "* filter=slow\n");
        write("../state/worktrees/app/slow/src/a.txt", "a\n");
        const auto ask = [&] {
            QTRY_VERIFY(findView());
            QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
            QVERIFY(closing().isEmpty());
            QTRY_COMPARE(closing(), id);
            QCOMPARE(textOf("questionNote"), "正在查看用过的 worktree…");
            QCOMPARE(agreeText(), "关闭");
        };
        // 取消以后，结果到了也不再询问
        ask();
        QTest::keyClick(win_, Qt::Key_Escape);
        QTest::qWait(1200);
        QVERIFY(closing().isEmpty() && order().contains(id));
        ask();
        QTRY_COMPARE(lineOf("slow"), "没有会丢失的内容");
        QCOMPARE(agreeText(), "关闭并删除 1 个");
        QTest::keyClick(win_, Qt::Key_Escape);
        // 没有等到就同意：只关闭，worktree 留着
        ask();
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTRY_VERIFY(!order().contains(id));
        QTest::qWait(1200);
        QVERIFY(QFile::exists(path + "/src/a.txt"));
        write("../app/.git/info/attributes", "");
        QTRY_VERIFY(findView());
    }

    void manageAll() {
        const QString shell = current();
        const QString two = create("two"), id = current();
        QProcess outside;  // 不在 cerdr 里的程序
        outside.setWorkingDirectory(two);
        outside.start("sleep", {"60"});
        QVERIFY(outside.waitForStarted());
        workspaces_->select(workspace(shell));
        QTRY_VERIFY(current() == shell && findView());
        rightClick(rowOf(shell));
        QTest::mouseClick(win_, Qt::LeftButton, {}, choice(1));
        QTRY_VERIFY(item("worktrees") && !lineOf("one").isEmpty());
        QTest::qWait(50);
        shot("manage-worktrees");
        QVERIFY2(lineOf("one").startsWith("1 处还没有提交的改动"), qPrintable(lineOf("one")));
        const QString used = QString("正在使用：工作区“%1”里的 sh；sleep  ·  ").arg(workspace(id)->label());
        QVERIFY2(lineOf("two").startsWith(used), qPrintable(lineOf("two")));
        QCOMPARE(textOf("worktreesUsed"), "正在使用的不能删除，关闭使用它的工作区时可以一起删除。");
        outside.kill();
        QVERIFY(outside.waitForFinished());
        QVERIFY2(lineOf("login").startsWith("没有会丢失的内容"), qPrintable(lineOf("login")));
        // 正在使用的不能选
        click("worktree-two");
        const auto chosen = [&] { return item("removeWorktrees")->property("text").toString(); };
        const QString before = chosen();
        click("worktree-one");
        QVERIFY(chosen() != before);
        click("removeWorktrees");
        QTRY_VERIFY(!item("worktree-one") && !item("worktree-login"));  // 没有用处的默认选中
        QCOMPARE(textOf("worktreesNote"), "");
        QTRY_VERIFY(!QDir(config() + "/../state/worktrees/app/one").exists());
        QVERIFY(QFile::exists(two + "/src/a.txt"));
        // 打开时转到已经在其中的工作区
        QVERIFY(item("worktree-two"));
        QTest::mouseMove(win_, middle("worktree-two"));
        QTRY_VERIFY(items("openWorktree", item("worktree-two")).first()->isVisible());
        QTest::mouseClick(win_, Qt::LeftButton, {}, items("openWorktree", item("worktree-two")).first()->mapToScene({10, 10}).toPoint());
        QTRY_VERIFY(!item("worktrees") && current() == id && findView());
    }
};

CERDR_TEST_MAIN(WorktreesTest)
#include "worktrees_test.moc"
