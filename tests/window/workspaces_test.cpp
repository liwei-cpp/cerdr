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
        QTRY_COMPARE(info(a)->status().state, "working");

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
        QCOMPARE(order(), QStringList({shell, a, b}));  // 位置不随状态变化
        QCOMPARE(info(a)->status().text, "rm -rf build");
        QCOMPARE(current(), shell);  // 不打断用户
        QTRY_COMPARE(headings(), QStringList({"cerdr", "/"}));
        QTRY_VERIFY(item("row-" + shell)->y() < item("row-" + a)->y() && item("row-" + a)->y() < item("row-" + b)->y());
        const Theme* theme = CerdrApi::of(engine_.get())->theme();
        QCOMPARE(dot(a), theme->waiting());
        QCOMPARE(dot(b), theme->done());
        QCOMPARE(dot(shell).alpha(), 0);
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

        // 其中有程序在运行，关闭前要先确认。默认是取消；再按一次关闭的快捷键就是同意，一直按住不算
        workspace(a)->select();
        QTRY_VERIFY(findView());
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QCOMPARE(closing(), a);
        QTest::qWait(50);
        shot("closing");
        QVERIFY2(question().startsWith("关闭“") && question().endsWith(" 正在运行，关闭后会结束"), qPrintable(question()));
        for (const auto key : {Qt::Key_Escape, Qt::Key_Return}) {
            QTest::keyClick(win_, key);
            QTRY_VERIFY(findView());
            QVERIFY(order().contains(a) && question().isEmpty());
            QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
            QCOMPARE(closing(), a);
        }
        QTest::mouseClick(win_, Qt::LeftButton, {}, {400, 60});  // 点击别处也是取消
        QTRY_VERIFY(findView());
        qt_handleKeyEvent(win_, QEvent::KeyPress, Qt::Key_W, kCtrlShift, "w");
        for (int i = 0; i < 3; ++i) qt_handleKeyEvent(win_, QEvent::KeyPress, Qt::Key_W, kCtrlShift, "w", true);
        qt_handleKeyEvent(win_, QEvent::KeyRelease, Qt::Key_W, kCtrlShift, "w");
        QTest::qWait(100);
        QCOMPARE(closing(), a);
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTRY_VERIFY(!order().contains(a));
        QTRY_VERIFY(findView());

        // 用鼠标和 Tab 键同意；在询问期间结束的，不用再回答
        workspace(b)->select();
        QTRY_VERIFY(findView());
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTRY_COMPARE(closing(), b);
        agree();
        QTRY_COMPARE(order(), QStringList{shell});
        run("sleep 60");
        QTRY_VERIFY(info(current()) && info(current())->running());
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTRY_VERIFY(!closing().isEmpty());
        QTest::keyClick(win_, Qt::Key_Tab);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_COMPARE(order(), QStringList{shell});
        run("sleep 1");
        QTRY_VERIFY(info(current()) && info(current())->running());
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QVERIFY(!question().isEmpty());
        QTRY_COMPARE(order(), QStringList{shell});
        QTRY_VERIFY(question().isEmpty());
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
        // 用分支名，同一个项目中重名的，后建的加编号；用户起的名字不加
        QCOMPARE(workspace(app)->label(), "main");
        QCOMPARE(workspace(moved)->label(), "main 2");
        QCOMPARE(workspace(moved)->fullLabel(), "web/app · main 2");
        QCOMPARE(workspace(old)->fullLabel(), "old/app · main");
        QCOMPARE(textOf(qPrintable("name-" + moved)), "main 2");
        workspace(app)->rename("登录");
        QTRY_COMPARE(workspace(app)->fullLabel(), "web/app · 登录");
        QCOMPARE(workspace(moved)->label(), "main");
        // 右边只写明在哪个子目录；layout 可以选择起了名字的也写明分支，以及在前面画分支的图标
        const auto place = [&](const QString& id) { return textOf(qPrintable("place-" + id)); };
        QCOMPARE(place(app), "");
        QCOMPARE(place(old), "");
        QCOMPARE(place(moved), "src");
        QCOMPARE(item("row-" + app)->height(), item("row-" + old)->height());
        write("settings.json", R"({"styles": {"workspaces": {"options": {"branch": true, "branchIcon": true}}}})");
        QTRY_COMPARE(place(app), "main");
        QCOMPARE(place(old), "");  // 名字就是分支
        QCOMPARE(place(moved), "src");
        QVERIFY(item("branch-" + app)->isVisible() && !item("branch-" + shell)->isVisible());
        QVERIFY(item("branch-" + app)->x() + 14 < item("name-" + app)->x());
        QCOMPARE(item("name-" + shell)->x(), item("name-" + app)->x());
        QTest::qWait(150);
        shot("branches");
        write("settings.json", "{}");
        QTRY_COMPARE(place(app), "");
        QVERIFY(!item("branch-" + app)->isVisible());
        workspace(app)->rename("main");
        QTRY_COMPARE(workspace(moved)->label(), "main 2");
        workspace(app)->rename("");
        QTRY_COMPARE(workspace(app)->name(), "");
        QCOMPARE(workspace(moved)->label(), "main 2");
        QTest::qWait(150);
        shot("projects");
        for (const QString& id : {old, moved, app}) {
            workspace(id)->select();
            QTRY_VERIFY(findView());
            type("exit");
            QTRY_VERIFY(!order().contains(id));
        }
        QTRY_VERIFY(current() == shell && findView());
        QCOMPARE(headings(), QStringList{"/"});
    }

    // 会不会丢失内容看有没有程序在运行，不看它在不在忙。停在命令提示符时直接关闭
    void runningPrograms() {
        const QString shell = current();
        TerminalInfo* t = info(shell);
        QVERIFY(!t->running());
        type("sleep 60");
        QTRY_VERIFY(t->running());
        QTRY_COMPARE(t->program(), "sleep");
        click("button-terminal");  // 用户打开的，焦点随之过去
        QTRY_COMPARE(workspaces_->current()->terminals().size(), 2);
        const auto focusSecond = [&] {  // findView 只找第一个终端
            view_ = qobject_cast<TerminalView*>(win_->activeFocusItem());
            return view_ && view_->term() != t->address();
        };
        QTRY_VERIFY(focusSecond() && view_->plainText().contains("$"));
        type("sleep 61 | cat");
        QTRY_COMPARE(workspaces_->current()->terminals()[1]->program(), "sleep");  // 刚启动时还是 shell 的名称

        // 在列表中关闭另一个工作区，不会转到它
        const TerminalView* const typing = view_;
        run("sleep 62");
        const QString other = current();
        workspace(shell)->select();
        QTRY_VERIFY(win_->activeFocusItem() == typing);
        view_ = qobject_cast<TerminalView*>(win_->activeFocusItem());
        QTest::mouseMove(win_, middle("row-" + other));
        QTRY_COMPARE(item("close-" + other)->opacity(), 1);
        QCOMPARE(dot(other).alpha(), 0);  // 让出位置
        click("close-" + other);
        QTRY_COMPARE(closing(), other);
        QCOMPARE(current(), shell);
        agree();
        QTRY_COMPARE(order(), QStringList{shell});
        QCOMPARE(current(), shell);
        QTRY_VERIFY(focusSecond());

        // 关闭整个工作区只问一次，列出全部
        QTest::mouseMove(win_, middle("row-" + shell));
        QTRY_COMPARE(item("close-" + shell)->opacity(), 1);
        QTest::qWait(50);
        shot("list-hover");
        click("close-" + shell);
        QTRY_COMPARE(question().count('\n'), 2);
        QCOMPARE(question().count("sleep 正在运行"), 2);
        QTest::qWait(50);
        shot("closing-two");
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(focusSecond());
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);  // 只有一个面板时，询问显示在它的中间
        QTRY_VERIFY(!closingPanel().isEmpty());
        QCOMPARE(question().count('\n'), 1);
        const QPointF center = item("question")->mapToScene(item("question")->boundingRect().center());
        QVERIFY(view_->mapRectToScene(view_->boundingRect()).contains(center));
        QTest::qWait(50);
        shot("closing-one");
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(focusSecond());
        QTest::keyClick(win_, Qt::Key_C, Qt::ControlModifier);
        QTRY_VERIFY(!workspaces_->current()->terminals()[1]->running());
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTRY_COMPARE(workspaces_->current()->terminals().size(), 1);
        QVERIFY(question().isEmpty());
        QTRY_VERIFY(findView());
        QTest::keyClick(win_, Qt::Key_C, Qt::ControlModifier);
        QTRY_VERIFY(!t->running());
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
            QTRY_VERIFY2(shows("\nonly-" + v->term().section('/', -1) + " 中文"), qPrintable(v->plainText()));
        }
        QVERIFY(!views[0]->plainText().contains("only-" + views[1]->term().section('/', -1) + ' '));
        QVERIFY(!views[1]->plainText().contains("only-" + views[0]->term().section('/', -1) + ' '));
        shot("two-terminals");
        // 按住 Ctrl 时，没有焦点的那个也显示能点的
        for (TerminalView* v : views) {
            QTest::mouseClick(win_, Qt::LeftButton, {}, v->mapToScene({50, 200}).toPoint());
            QTRY_VERIFY(v->hasActiveFocus());
            view_ = v;
            type("clear; echo https://a.cn");
            QTRY_VERIFY(v->plainText().startsWith("https://a.cn\n"));
        }
        QTest::keyPress(win_, Qt::Key_Control, Qt::ControlModifier);
        QTRY_VERIFY(underlined(views[0], 5, 0) && underlined(views[1], 5, 0));
        QTest::keyRelease(win_, Qt::Key_Control);
        QTRY_VERIFY(!underlined(views[0], 5, 0) && !underlined(views[1], 5, 0));
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);  // 只关闭有焦点的面板
        QTRY_COMPARE(workspaces_->current()->terminals().size(), 1);
        QTRY_VERIFY(findView());
    }

    // 从界面打开时按大小决定怎样排列：够高时上下，再打开一个就放不下，改为标签页
    void tabs() {
        const QString before = current();
        workspaces_->create({{"folder", "/usr/share"}});
        QTRY_VERIFY(current() != before && findView());
        CerdrApi* const api = CerdrApi::of(engine_.get());
        const auto visible = [&](const char* name) {
            QList<QQuickItem*> found;
            for (QQuickItem* i : items(name))
                if (i->isVisible()) found << i;
            return found;
        };
        const auto panels = [&] {
            QList<PanelInfo*> found;
            for (QObject* p : workspaces_->current()->panels()->items()) found << static_cast<PanelInfo*>(p);
            return found;
        };
        const auto focused = [&](const PanelInfo* p) {
            view_ = qobject_cast<TerminalView*>(win_->activeFocusItem());
            return view_ && view_->isVisible() && view_->term() == p->input()["term"].toString();
        };
        const auto tell = [&](const PanelInfo* p, const QString& text) {
            api->link()->send({{"t", "term.text"}, {"term", p->input()["term"].toString()}, {"text", text + "\n"}});
        };
        QCOMPARE(visible("panelBar").size(), 0);  // 只有一个终端时没有标题栏

        api->call("terminal.open");
        QTRY_COMPARE(visible("terminal").size(), 2);
        QTRY_COMPARE(visible("panelBar").size(), 2);
        QTRY_VERIFY(focused(panels()[1]));
        QTRY_VERIFY(shows("$"));
        const QList<QQuickItem*> two = visible("terminal");
        QCOMPARE(two[0]->mapToScene({}).x(), two[1]->mapToScene({}).x());
        QVERIFY(two[1]->mapToScene({}).y() - two[0]->mapToScene({}).y() > 200);
        QTRY_COMPARE(visible("barTitle")[0]->property("text").toString(), "/usr/share");  // 用来分清它们
        QVERIFY(visible("barTitle")[0]->property("color") != visible("barTitle")[1]->property("color"));
        type("sleep 63");
        QTRY_COMPARE(visible("barTitle")[1]->property("text").toString(), "sleep");
        shot("two-rows");

        api->call("terminal.open");
        QTRY_COMPARE(panels().size(), 3);
        PanelInfo* const a = panels()[0];
        PanelInfo* const b = panels()[1];
        PanelInfo* const c = panels()[2];
        QTRY_COMPARE(visible("terminal").size(), 1);
        QTRY_VERIFY(focused(c));  // 新打开的在前面
        QCOMPARE(visible("panelBar").size(), 1);
        QTRY_COMPARE(visible("tabTitle").size(), 3);
        QVERIFY(view_->height() > 500);
        QTRY_VERIFY(shows("$"));

        click("tab-" + a->id());
        QTRY_VERIFY(focused(a));
        QCOMPARE(visible("terminal").size(), 1);
        type("echo in-$((40+2))");
        QTRY_VERIFY(shows("in-42"));

        // 放大时换到另一页，仍然是放大的
        QTest::keyClick(win_, Qt::Key_M, kCtrlShift);
        QTRY_VERIFY(a->maximized());
        click("tab-" + c->id());
        QTRY_VERIFY(focused(c));
        QVERIFY(c->maximized() && !a->maximized() && !shows("in-42"));
        QTest::keyClick(win_, Qt::Key_M, kCtrlShift);
        QTRY_VERIFY(!c->maximized());
        QVERIFY(!c->hidden() && a->hidden() && b->hidden());

        // 后面的那一页需要用户处理：标签上有标记，跳转时显示它
        QCOMPARE(visible("tabMark").size(), 0);
        tell(a, report("state=blocked:kind=permission:app=demo:msg=cm0gLXJmIGJ1aWxk"));
        QTRY_COMPARE(visible("tabMark").size(), 1);
        QCOMPARE(waiting(), QStringList{current()});
        QTest::qWait(150);
        shot("tabs");
        QVERIFY(focused(c));
        QTest::keyClick(win_, Qt::Key_J, kCtrlShift);
        QTRY_VERIFY(focused(a));

        // 关闭后面的一页不影响正在看的；其中有程序在运行时先显示它，再询问
        click("closeTab-" + c->id());
        QTRY_COMPARE(panels().size(), 2);
        QVERIFY(focused(a) && question().isEmpty());
        QTRY_COMPARE(visible("tabTitle").size(), 2);
        click("closeTab-" + b->id());
        QTRY_COMPARE(question(), "关闭“sleep”？\nsleep 正在运行，关闭后会结束");
        QVERIFY(!b->hidden());
        QTest::qWait(50);
        shot("closing-tab");
        agree();
        QTRY_COMPARE(panels().size(), 1);
        QTRY_VERIFY(focused(a));
        QTRY_COMPARE(visible("panelBar").size(), 0);
    }

    // 用鼠标拖动分界线、标题栏和标签页
    void dragging() {
        const QString before = current();
        workspaces_->create({{"folder", "/usr/share"}});
        QTRY_VERIFY(current() != before && findView());
        CerdrApi* const api = CerdrApi::of(engine_.get());
        const auto panel = [&](int i) {
            return static_cast<PanelInfo*>(workspaces_->current()->panels()->items().value(i));
        };
        // 面板在窗口中的位置，看不到时为空
        const auto rectOf = [&](const PanelInfo* p) {
            for (QQuickItem* i : items("terminal")) {
                const auto* v = qobject_cast<TerminalView*>(i);
                if (!v || !v->isVisible() || v->term() != p->input()["term"].toString()) continue;
                QQuickItem* slot = i->parentItem()->parentItem()->parentItem();  // 终端 → Panel → PanelHost → PanelSlot
                return slot->mapRectToScene(slot->boundingRect()).toRect();
            }
            return QRect();
        };
        const auto shadow = [&] {
            const QQuickItem* i = item("shadow");
            return i && i->isVisible() ? i->mapRectToScene(i->boundingRect()).toRect() : QRect();
        };
        const auto drag = [&](QPoint from, QPoint to) {
            QTest::mousePress(win_, Qt::LeftButton, {}, from);
            for (int k = 1; k <= 8; ++k) QTest::mouseMove(win_, from + (to - from) * k / 8, 5);
        };
        const auto drop = [&](QPoint at) { QTest::mouseRelease(win_, Qt::LeftButton, {}, at); };

        api->call("terminal.open");
        QTRY_VERIFY(panel(1) && !rectOf(panel(1)).isEmpty() && rectOf(panel(1)).top() > rectOf(panel(0)).bottom());
        QTRY_COMPARE(items("panelBar").size(), 2);
        QTRY_VERIFY(!items("closePanel").isEmpty());
        PanelInfo* const a = panel(0);
        PanelInfo* const b = panel(1);
        QRect ra = rectOf(a), rb = rectOf(b);

        // 分界线：拖动时立即变化，松手后不变
        const QPoint line(ra.center().x(), ra.bottom() + 1), up = line - QPoint(0, 120);
        drag(line, up);
        QTRY_COMPARE(rectOf(a).height(), ra.height() - 120);
        shot("dragging-line");
        drop(up);
        QTest::qWait(100);
        QCOMPARE(rectOf(a).height(), ra.height() - 120);
        QCOMPARE(rectOf(b).height(), rb.height() + 120);
        QTest::mouseMove(win_, up + QPoint(3, 0));
        QTRY_VERIFY(item("dividerLine")->isVisible());
        QTRY_COMPARE(win_->cursor().shape(), Qt::SplitVCursor);
        drag(up, QPoint(up.x(), 0));  // 不能小到看不见
        drop(QPoint(up.x(), 0));
        QTest::qWait(100);
        QCOMPARE(rectOf(a).height(), 28);
        drag(QPoint(up.x(), rectOf(a).bottom() + 1), line);
        drop(line);
        QTRY_COMPARE(rectOf(a).height(), ra.height());

        // 抓住标题栏放到上面那个的右边。阴影就是松手后的位置
        ra = rectOf(a);
        rb = rectOf(b);
        const QPoint title = rb.topLeft() + QPoint(200, 12), right(ra.right() - 40, ra.center().y());
        drag(title, right);
        QTRY_VERIFY(!shadow().isEmpty());
        QTest::qWait(30);
        shot("dragging-panel");
        const QRect wanted = shadow();
        const QImage picture = screenshot();  // 确实画在面板的上面
        const QColor accent = api->theme()->accent();
        QCOMPARE(picture.pixelColor(wanted.topLeft() + QPoint(1, 1)), accent);
        QCOMPARE(picture.pixelColor(wanted.bottomRight() - QPoint(1, 1)), accent);
        QVERIFY(item("movingName")->isVisible());
        QCOMPARE(picture.pixelColor(item("movingName")->mapToScene({4, 13}).toPoint()), api->theme()->raised());
        QVERIFY(wanted.left() > ra.center().x() - 5 && wanted.height() > 600);
        QCOMPARE(rectOf(b), rb);  // 松手之前不动
        QTest::keyClick(win_, Qt::Key_Escape);  // 放弃
        QTRY_VERIFY(shadow().isEmpty());
        drop(right);
        QTest::qWait(100);
        QCOMPARE(rectOf(b), rb);
        drag(title, right);
        QTRY_COMPARE(shadow(), wanted);
        drop(right);
        QTRY_COMPARE(rectOf(b), wanted);
        QTRY_VERIFY(shadow().isEmpty());
        QTRY_VERIFY(b->active());

        // 放回自己的位置没有变化；放到另一个终端的中间，排成标签页
        drag(wanted.topLeft() + QPoint(200, 12), wanted.center());
        QTest::qWait(60);
        QVERIFY(shadow().isEmpty());
        QTest::mouseMove(win_, rectOf(a).center() - QPoint(5, 0), 5);
        QTest::mouseMove(win_, rectOf(a).center(), 5);
        QTRY_VERIFY(!shadow().isEmpty());
        drop(rectOf(a).center());
        QTRY_COMPARE(b->tabs().size(), 2);
        QTRY_VERIFY(!b->hidden() && a->hidden());

        // 拖动后面的那个标签，放到下边缘；普通的点击仍然是切换
        click("tab-" + a->id());
        QTRY_VERIFY(!a->hidden() && b->hidden());
        const QRect both = rectOf(a);
        const QPoint bottom(both.center().x(), both.bottom() - 60);
        drag(middle("tab-" + b->id()), bottom);
        QTRY_VERIFY(!shadow().isEmpty());
        shot("dragging-tab");
        drop(bottom);
        QTRY_VERIFY(!a->hidden() && !b->hidden());
        QTRY_VERIFY(rectOf(b).top() > rectOf(a).bottom());
        QTRY_VERIFY(b->active());

        // 整个工作区的边缘
        const QPoint edge(both.left() + 4, both.center().y());
        drag(rectOf(b).topLeft() + QPoint(200, 12), edge);
        QTRY_COMPARE(shadow().left(), both.left());
        drop(edge);
        QTRY_COMPARE(rectOf(b).height(), both.height());
        QCOMPARE(rectOf(b).left(), both.left());
        QTRY_VERIFY(std::abs(rectOf(b).width() - both.width() / 3) < 3);
        QVERIFY2(problem().isEmpty(), qPrintable(problem()));
        QTRY_COMPARE(items("panelBar").size(), 2);
        shot("dragged");

        // 两层切分：b 在左边，右边不够宽，a 和 c 排成上下。拖动里面那一层的线，只有这两个变化
        api->call("terminal.open");
        QTRY_VERIFY(panel(2) && !rectOf(panel(2)).isEmpty());
        PanelInfo* const c = panel(2);
        QTRY_COMPARE(items("panelBar").size(), 3);
        QTRY_VERIFY(rectOf(c).top() > rectOf(a).bottom() && rectOf(c).left() == rectOf(a).left());
        const QRect oldA = rectOf(a), oldB = rectOf(b), oldC = rectOf(c);
        const QPoint inner(oldA.center().x(), oldA.bottom() + 1);
        drag(inner, inner + QPoint(0, 90));
        QTRY_COMPARE(rectOf(a).height(), oldA.height() + 90);
        drop(inner + QPoint(0, 90));
        QTest::qWait(100);
        QCOMPARE(rectOf(a).height(), oldA.height() + 90);
        QCOMPARE(rectOf(c).height(), oldC.height() - 90);
        QCOMPARE(rectOf(b), oldB);
        shot("dragged-inner");
        const QString done = current();
        workspaces_->closeNow(workspaces_->current());
        QTRY_VERIFY(!order().contains(done) && !current().isEmpty());
        QTRY_VERIFY(findView());
    }

    // 调整保存在 layout 之外：重新打开窗口后还在，可以恢复，也可以另存为新的 layout
    void savingLayout() {
        CerdrApi* api = CerdrApi::of(engine_.get());
        const auto width = [&] { return item("row-" + current())->width(); };  // 列表的宽度
        const auto widen = [&](int by) {
            const QPoint from(int(width()), 400);
            QTest::mousePress(win_, Qt::LeftButton, {}, from);
            for (int k = 1; k <= 5; ++k) QTest::mouseMove(win_, from + QPoint(by * k / 5, 0), 5);
            QTest::mouseRelease(win_, Qt::LeftButton, {}, from + QPoint(by, 0));
        };
        const auto shown = [&](const char* name) { return item(name) && item(name)->isVisible(); };
        api->call("layout.restore");  // 前面的测试移动过面板
        QTRY_VERIFY(!api->layout()["adjusted"].toBool() && !workspaces_->current()->adjusted());
        const auto settings = [&] {
            api->call("settings.show");
            QTRY_VERIFY(item("settings") && item("settings")->hasActiveFocus());
            QTest::qWait(100);
        };
        const auto leave = [&] {
            QTest::keyClick(win_, Qt::Key_Escape);
            QTRY_VERIFY(!item("settings"));
        };
        settings();
        QVERIFY(!shown("restoreLayout") && !shown("saveLayout"));  // 没有调整过
        leave();

        QCOMPARE(width(), 250.0);
        widen(60);
        QTRY_COMPARE(width(), 310.0);
        QTRY_VERIFY(api->layout()["adjusted"].toBool());
        QTest::qWait(50);
        QCOMPARE(width(), 310.0);
        engine_.reset();
        openWindow();
        api = CerdrApi::of(engine_.get());
        QTRY_COMPARE(width(), 310.0);

        settings();
        QVERIFY(shown("restoreLayout") && shown("saveLayout"));
        shot("settings-adjusted");
        click("restoreLayout");
        QTRY_COMPARE(width(), 250.0);
        QTRY_VERIFY(!shown("restoreLayout"));  // 设置还开着
        leave();

        // 工具栏拖高以后还能缩回来
        const auto top = [&] {  // 工具栏的下边，即那条横的分界线
            for (const QQuickItem* i : items("divider")) {
                const QRectF line = i->mapRectToScene(i->boundingRect());
                if (i->isVisible() && line.width() > line.height() && line.left() > 200) return line.top() + 3;
            }
            return -1.0;
        };
        const double thin = top();
        QVERIFY(thin > 0);
        const auto taller = [&](int by) {
            const QPoint from(700, int(top()));
            QTest::mousePress(win_, Qt::LeftButton, {}, from);
            for (int k = 1; k <= 5; ++k) QTest::mouseMove(win_, from + QPoint(0, by * k / 5), 5);
            QTest::mouseRelease(win_, Qt::LeftButton, {}, from + QPoint(0, by));
        };
        taller(30);
        QTRY_COMPARE(top(), thin + 30);
        QTRY_VERIFY(api->layout()["adjusted"].toBool());
        QTest::qWait(50);
        taller(-30);
        QTRY_COMPARE(top(), thin);
        QTRY_VERIFY(!api->layout()["adjusted"].toBool());  // 拖回原处，等于没有调整

        widen(-50);
        QTRY_COMPARE(width(), 200.0);
        QTRY_VERIFY(api->layout()["adjusted"].toBool());
        settings();
        click("saveLayout");
        QTRY_VERIFY(shown("layoutName") && item("layoutName")->hasActiveFocus());
        QTest::keyClick(win_, Qt::Key_Escape);  // 不另存了
        QTRY_VERIFY(!shown("layoutName") && shown("settings"));
        click("saveLayout");
        QTRY_VERIFY(shown("layoutName") && item("layoutName")->hasActiveFocus());
        for (const char c : {'m', 'i', 'n', 'e'}) QTest::keyClick(win_, c);
        QTest::qWait(50);
        shot("naming-layout");
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_COMPARE(api->layout()["id"].toString(), "mine");
        QTRY_VERIFY2(problem().contains("“mine”"), qPrintable(problem()));
        QVERIFY(!api->layout()["adjusted"].toBool());
        QCOMPARE(width(), 200.0);
        QVERIFY(QFile::exists(config() + "/layouts/mine.json"));
        QVERIFY(QFile::remove(config() + "/settings.json"));
        QTRY_COMPARE(api->layout()["id"].toString(), "main");
        QTRY_COMPARE(width(), 250.0);  // 原来的 layout 没有变
        leave();
        QTRY_VERIFY(findView());
    }

    // 后台程序停止以后画面停在原处，因此要让用户看出来，除了重新连接什么也不能做
    void disconnected() {
        const auto brightest = [&] {  // 左边的列表中最亮的颜色，也就是文字
            const QImage image = screenshot();
            int found = 0;
            for (int y = 0; y < image.height() / 2; ++y)
                for (int x = 0; x < 200; ++x) found = std::max(found, image.pixelColor(x, y).lightness());
            return found;
        };
        const QString other = current();
        workspaces_->create({{"folder", dir_.path()}});
        QTRY_VERIFY(current() != other && findView());
        QTRY_VERIFY(shows("$"));
        type("cat");
        QTRY_VERIFY(info(current())->running());
        const QString used = current();
        const int bright = brightest();
        QVERIFY(!item("disconnected")->isVisible());
        setClosing(workspace(used));  // 正在询问时断开，不用再回答
        QTRY_VERIFY(!closing().isEmpty());

        stopServer();
        QVERIFY(closing().isEmpty() && problem().isEmpty());
        QTest::qWait(50);
        shot("disconnected");
        QCOMPARE(textOf("disconnectedTitle"), "后台程序已经停止");
        QVERIFY2(brightest() < bright * 2 / 3, qPrintable(QString("%1 → %2").arg(bright).arg(brightest())));
        const QQuickItem* box = item("disconnected");
        QCOMPARE(box->mapRectToScene(box->boundingRect()).center().toPoint(), QPoint(win_->width() / 2, win_->height() / 2));

        const QString text = view_->plainText();
        click("row-" + other);
        QTest::mouseClick(win_, Qt::RightButton, {}, {600, 100});
        for (const auto key : {Qt::Key_N, Qt::Key_W, Qt::Key_Down}) QTest::keyClick(win_, key, kCtrlShift);
        QTest::keyClick(win_, 'x');
        qt_handleKeyEvent(win_, QEvent::KeyPress, Qt::Key_Return, {}, "\r", true);  // 一直按着的回车
        QTest::qWait(100);
        QVERIFY(item("disconnected")->isVisible() && !item("newWorkspace"));
        QVERIFY(current() == used && closing().isEmpty() && problem().isEmpty());
        QCOMPARE(view_->plainText(), text);

        // 刚连上时还是旧画面，这时输入的不能送给终端：重启后终端重新编号，同一个地址可能是别的终端
        const ServerLink* link = CerdrApi::of(engine_.get())->link();
        bool early = false, covered = false;
        const auto connected = connect(link, &ServerLink::readyChanged, this, [&] {
            QMetaObject::invokeMethod(this, [&] {
                early = !workspaces_->ready();
                covered = item("disconnected")->isVisible();
                for (const char c : QByteArray("lost"))  // 输入期间可能已经恢复，恢复以后的应该送到
                    if (!workspaces_->ready()) QTest::keyClick(win_, c);
            }, Qt::QueuedConnection);
        });
        QTest::keyClick(win_, Qt::Key_Enter, Qt::KeypadModifier);
        QTRY_VERIFY(!item("disconnected")->isVisible());
        disconnect(connected);
        QVERIFY(early && covered && workspaces_->ready());
        QCOMPARE(current(), used);
        QTRY_VERIFY(findView());  // 键盘焦点回到终端
        QTRY_VERIFY(shows("$"));
        QVERIFY(problem().isEmpty());
        type("echo back-$((1+1))");
        QTRY_VERIFY2(shows("back-2"), qPrintable(state()));
        QVERIFY(!shows("lost"));
        workspace(used)->close();
        QTRY_VERIFY(!order().contains(used) && findView());
        workspace(other)->select();  // 关闭后换到哪一个，与还有哪些工作区有关
        QTRY_VERIFY(current() == other && findView());
    }

    // 窗口开着时后台程序停止，重新连接后接着原来的：面板相同，其中换成了新的终端
    void restarted() {
        write("../bin/claude", "#!/bin/sh\necho \"resumed $2\"\nread x\necho \"got $x\"\nread x\n");
        QVERIFY(QFile::setPermissions(dir_.path() + "/bin/claude", QFile::ReadOwner | QFile::ExeOwner));
        write("../hook.json", R"({"hook_event_name":"SessionStart","session_id":"abc"})");
        const QString shell = current();
        const auto open = [&](const QString& folder) {
            const QString before = current();
            workspaces_->create({{"folder", folder}});
            QTRY_VERIFY(current() != before && findView());
            QTRY_VERIFY(shows("$"));
        };
        open(dir_.path());
        const QString agent = current(), panel = workspace(agent)->panels()->items().value(0)->property("id").toString();
        type("\"$CERDR_CLI\" hook < hook.json; " + report("state=working") + "echo reported; cat");
        QTRY_VERIFY(shows("\nreported"));
        QTRY_COMPARE(info(agent)->status().state, "working");
        workspace(shell)->select();
        QTRY_VERIFY(current() == shell && findView());
        const QStringList before = order();

        qputenv("PATH", dir_.path().toUtf8() + "/bin:" + qgetenv("PATH"));
        stopServer();
        click("disconnected-retry");
        QTRY_VERIFY(!item("disconnected")->isVisible());
        QTRY_COMPARE(waiting(), QStringList{agent});  // 没有做完的需要处理
        QCOMPARE(order(), before);
        QCOMPARE(current(), shell);
        QTRY_VERIFY(findView());
        QTRY_VERIFY(shows("$"));
        type("echo again-$((1+1))");
        QTRY_VERIFY(shows("again-2"));
        QTRY_COMPARE(agentLines().value(0), "等你处理");
        QVERIFY2(agentLines().value(1).endsWith("被中断"), qPrintable(agentLines().value(1)));
        QTest::qWait(200);
        shot("interrupted");

        QTest::keyClick(win_, Qt::Key_J, kCtrlShift);
        QTRY_VERIFY(current() == agent && findView());
        QTRY_VERIFY(shows("resumed abc"));
        QCOMPARE(workspace(agent)->panels()->items().value(0)->property("id").toString(), panel);
        QCOMPARE(view_->plainText().count("claude --resume abc"), 1);
        QCOMPARE(waiting(), QStringList{agent});  // 只是看一看，还没有决定要不要继续
        shot("resumed");
        type("go");
        QTRY_VERIFY(shows("got go"));
        QTRY_COMPARE(waiting(), QStringList());
        type("");
        QTRY_VERIFY(!info(agent)->running());  // 退出后回到 shell
        workspace(agent)->close();
        QTRY_VERIFY(!order().contains(agent));
        workspace(shell)->select();
        QTRY_VERIFY(current() == shell && findView());
    }
};

CERDR_TEST_MAIN(WorkspacesTest)
#include "workspaces_test.moc"
