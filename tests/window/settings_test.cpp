// 设置窗口，以及“键盘给鼠标所在的面板”。
#include "window_test.h"

class SettingsTest : public WindowTest {
    Q_OBJECT
    CerdrApi* api() const { return CerdrApi::of(engine_.get()); }
    bool shown(const char* name) const { return item(name) && item(name)->isVisible(); }
    // 已经拿到键盘。只看见还不够，这时按键会交给原来的
    bool ready(const char* name) const { return shown(name) && item(name)->hasActiveFocus(); }
    bool open() const { return ready("settings"); }
    void openSettings() {
        if (open()) return;
        api()->call("settings.show");
        QTRY_VERIFY(open());
        QTest::qWait(100);  // 等它排好位置
    }
    QString file() const {
        QFile f(config() + "/settings.json");
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }
    bool selected(const char* option) const { return item(option)->property("selected").toBool(); }
    QPoint in(const QString& name, qreal x = 0.5, qreal y = 0.5) const {
        const QQuickItem* i = item(name);
        return i->mapToScene({i->width() * x, i->height() * y}).toPoint();
    }
    void moveTo(const QPoint& to) {  // 鼠标真的移过去，不是跳过去
        for (const QPoint& p : {to - QPoint(3, 0), to}) {
            QTest::mouseMove(win_, p);
            QTest::qWait(30);
        }
    }

private slots:
    void init() {
        if (!engine_) openWindow();
        if (current().isEmpty()) workspaces_->create({{"folder", QDir::currentPath()}});
        QTRY_VERIFY(!current().isEmpty() && findView());
    }

    // 从菜单打开；layout 列表和样式盖在上面，关掉以后回到它
    void opensAndReturns() {
        write("layouts/below.json", R"({ "title": "下方", "workspace": { "column": [{ "function": "terminal.open", "open": true }, { "other": true, "size": 300 }] } })");
        press("Ctrl+Shift+P");
        QTRY_VERIFY(shown("action-settings.show") && shown("action-help.show"));
        QVERIFY(!item("action-layout.choose"));
        QTest::qWait(100);
        shot("settings-menu");
        click("action-settings.show");
        QTRY_VERIFY(open() && !item("modMenu"));
        QCOMPARE(textOf("settingsLayout"), "默认");
        QVERIFY(!shown("settingsPlaces") && !shown("layoutName") && !shown("ownSounds"));
        QTest::qWait(100);
        shot("settings");

        click("chooseLayout");
        QTRY_VERIFY(ready("layoutList") && !shown("settings"));
        QTest::qWait(100);
        press("Esc");
        QTRY_VERIFY(!item("layoutList") && open());
        click("chooseLayout");
        QTRY_VERIFY(ready("layoutList"));
        press("Ctrl+Shift+L");  // 列表自己的快捷键只关掉列表
        QTRY_VERIFY(!item("layoutList") && open());
        click("chooseLayout");
        QTRY_VERIFY(shown("layoutRow-below"));
        QTest::qWait(100);
        click("layoutRow-below");
        QTRY_COMPARE(api()->layout()["id"].toString(), "below");
        QTRY_VERIFY(open());
        QTRY_COMPARE(textOf("settingsLayout"), "下方");
        api()->call("layout.use", {{"name", "main"}});
        QTRY_COMPARE(textOf("settingsLayout"), "默认");

        click("adjustStyles");
        QTRY_VERIFY(ready("styleList") && !shown("settings"));
        press("Esc");
        QTRY_VERIFY(!item("styleList") && open());
        press("Ctrl+Shift+O");  // 用快捷键打开的代替它
        QTRY_VERIFY(ready("fileFinder") && !item("settings"));
        press("Esc");
        QTRY_VERIFY(!item("fileFinder"));
        QTRY_VERIFY(findView());

        openSettings();
        press("Esc");
        QTRY_VERIFY(!item("settings"));
        QTRY_VERIFY(findView());
        QCOMPARE(problem(), QString());
    }

    // 没有工作区时也能打开，关掉以后回到“新建”
    void noWorkspace() {
        while (!current().isEmpty()) {
            const QString last = current();
            workspaces_->closeNow(workspaces_->current());
            QTRY_VERIFY(current() != last);
        }
        QTRY_VERIFY(shown("newWorkspace"));
        openSettings();
        QVERIFY(!shown("newWorkspace"));
        click("chooseLayout");
        QTRY_VERIFY(ready("layoutList"));
        press("Esc");
        QTRY_VERIFY(!item("layoutList") && open());
        press("Esc");
        QTRY_VERIFY(!item("settings") && shown("newWorkspace") && item("newWorkspace")->hasActiveFocus());
    }

    // 声音：“开”是去掉这一项，因此仍用 layout 的
    void sounds() {
        write("settings.json", "{\n  // 我的设置\n  \"theme\": \"dark\"\n}\n");
        QTRY_COMPARE(api()->settings()["theme"].toString(), "dark");
        openSettings();
        QVERIFY(selected("sounds-on") && !selected("sounds-off"));
        click("sounds-off");
        QTRY_VERIFY(selected("sounds-off") && !selected("sounds-on"));
        QVERIFY(file().contains("\"sounds\": false") && file().contains("// 我的设置"));
        click("sounds-on");
        QTRY_VERIFY(selected("sounds-on"));
        QVERIFY(!file().contains("sounds") && file().contains("// 我的设置"));
        write("settings.json", R"({ "sounds": { "done": false } })");
        QTRY_VERIFY(shown("ownSounds") && !shown("sounds-on"));
        QTest::qWait(100);
        shot("settings-own-sounds");
        QVERIFY(QFile::remove(config() + "/settings.json"));
        QTRY_VERIFY(shown("sounds-on"));
        press("Esc");
        QTRY_VERIFY(!item("settings"));
    }

    // 键盘给鼠标所在的面板
    void followsMouse() {
        for (const char* id : {"one", "two"})
            installMod(id, "\"area\": \"right\"",
                       QStringLiteral("Panel { focusItem: a; Rectangle { color: \"#334455\"; anchors.fill: parent; objectName: \"%1\"; Item { id: a; objectName: \"%1Keys\" } } }\n").arg(id));
        installMod("still", "\"area\": \"right\"", "Panel { Rectangle { color: \"#554433\"; anchors.fill: parent; objectName: \"still\" } }\n");
        QTRY_VERIFY(api()->catalog()->mod("one") && api()->catalog()->mod("two") && api()->catalog()->mod("still"));
        const auto has = [&](const char* name) { return item(name) && item(name)->hasActiveFocus(); };
        const auto terminal = [&] { return view_ && view_->hasActiveFocus(); };
        moveTo(view_->mapToScene({200, 300}).toPoint());
        api()->open("one");
        QTRY_VERIFY(has("oneKeys"));
        QTest::qWait(150);
        const QPoint left = view_->mapToScene({view_->width() / 2, 300}).toPoint();

        // 默认：移过去不算，要单击
        moveTo(in("one"));
        moveTo(left);
        QTest::qWait(100);
        QVERIFY(has("oneKeys"));
        openSettings();
        QVERIFY(selected("focus-click"));
        click("focus-hover");
        QTRY_VERIFY(selected("focus-hover"));
        QVERIFY(file().contains("\"focus\": \"hover\""));
        moveTo(left);  // 设置还开着，不换
        moveTo(in("one"));
        moveTo(left);
        QTest::qWait(50);
        QVERIFY(open());
        press("Esc");
        QTRY_VERIFY(has("oneKeys"));

        moveTo(left + QPoint(20, 10));  // 没有离开过这个面板
        QTest::qWait(100);
        QVERIFY(has("oneKeys"));
        moveTo(in("one"));
        QVERIFY(has("oneKeys"));
        moveTo(left);
        QTRY_VERIFY(terminal());
        type("echo typed-here");
        QTRY_VERIFY(shows("\ntyped-here"));
        moveTo(in("one"));
        QTRY_VERIFY(has("oneKeys"));

        // 新打开的面板拿到键盘。鼠标停着的地方不算移过去，再离开一次才算
        moveTo(left);
        QTRY_VERIFY(terminal());
        api()->open("two");
        QTRY_VERIFY(has("twoKeys"));
        QTest::qWait(150);
        moveTo(view_->mapToScene({60, 60}).toPoint());
        QTest::qWait(100);
        QVERIFY(has("twoKeys"));

        // 按着键拖动时不换，松开以后在那里再动一下也不算
        moveTo(in("two"));
        moveTo(view_->mapToScene({60, 60}).toPoint());
        QTRY_VERIFY(terminal());
        QTest::mousePress(win_, Qt::LeftButton, {}, view_->mapToScene({60, 60}).toPoint());
        for (const qreal x : {0.2, 0.5}) QTest::mouseEvent(QTest::MouseMove, win_, Qt::LeftButton, {}, in("two", x));
        QTest::mouseRelease(win_, Qt::LeftButton, {}, in("two"));
        moveTo(in("two") + QPoint(5, 5));
        QTest::qWait(100);
        QVERIFY(terminal());

        // 不需要键盘的面板和列表不拿走键盘
        api()->open("still");
        QTRY_VERIFY(item("still"));
        QTest::qWait(150);
        moveTo(view_->mapToScene({60, 60}).toPoint());
        moveTo(in("still"));
        moveTo(view_->mapToScene({60, 60}).toPoint());
        QTRY_VERIFY(terminal());
        moveTo(in("still"));
        moveTo(in("row-" + current()));
        QTest::qWait(100);
        QVERIFY(terminal());

        // 列表里正在改名时，鼠标移开不打断
        const QString row = "row-" + current();
        QTest::mouseClick(win_, Qt::RightButton, {}, in(row));
        QTRY_VERIFY(!items("menuItem").isEmpty());
        QTest::qWait(100);
        for (QQuickItem* i : items("menuItem"))
            for (QQuickItem* part : allItems(i))
                if (part->property("text").toString() == "改名") QTest::mouseClick(win_, Qt::LeftButton, {}, part->mapToScene({5, 5}).toPoint());
        const auto naming = [&] { return win_->activeFocusItem() && win_->activeFocusItem()->inherits("QQuickTextInput"); };
        QTRY_VERIFY(naming());
        moveTo(view_->mapToScene({60, 60}).toPoint());
        QTest::qWait(100);
        QVERIFY(naming());
        press("Esc");
        QTRY_VERIFY(terminal());

        openSettings();
        click("focus-click");
        QTRY_VERIFY(selected("focus-click"));
        QVERIFY(!file().contains("focus"));
        press("Esc");
        QTRY_VERIFY(terminal());
        moveTo(in("two"));
        QTest::qWait(100);
        QVERIFY(terminal());
        QCOMPARE(problem(), QString());
    }
};

CERDR_TEST_MAIN(SettingsTest)
#include "settings_test.moc"
