// Ctrl+F1 的窗口：当前的 mod 和 cerdr 自己的快捷键，没有工作区时怎样；终端和笔记列出的每一个快捷键都按一遍。
// 编辑器的在 language_test 中，审阅的在 review_test 中。
#include <QClipboard>
#include <QGuiApplication>

#include "window_test.h"

class HelpTest : public WindowTest {
    Q_OBJECT
    static constexpr const char* kOpen = "Ctrl+F1";

    CerdrApi* api() const { return CerdrApi::of(engine_.get()); }
    bool open() const { return item("help") && item("help")->isVisible() && item("help")->hasActiveFocus(); }  // 也拿到了键盘
    bool shown(const char* name) const { return item(name) && item(name)->isVisible(); }
    // 各行右边写的按键。name 是功能，或者 mod 的那一行写的内容
    QString key(const QString& name) const { return item("key-" + name) ? item("key-" + name)->property("text").toString() : "没有"; }
    int rows() const {  // 上半部分有几行
        int n = 0;
        for (QQuickItem* i : allItems(item("helpMod"))) n += i->objectName().startsWith("key-");
        return n;
    }

private slots:
    void init() {
        if (!engine_) openWindow();
        if (current().isEmpty()) workspaces_->create({{"folder", QDir::currentPath()}});
        QTRY_VERIFY(!current().isEmpty() && findView());
    }

    // 内容，以及怎样打开和关闭
    void opensAndCloses() {
        press(kOpen);
        QTRY_VERIFY(open());
        QCOMPARE(textOf("helpTitle"), "终端");
        QVERIFY(textOf("helpAbout").contains("命令行"));
        QCOMPARE(key("全选"), "Ctrl+Shift+A");
        QCOMPARE(key("打开网址或文件"), "Ctrl+点击");
        QCOMPARE(key("翻看以前的输出"), "Shift+PgUp   Shift+PgDown");
        QCOMPARE(key("放大和缩小文字"), "Ctrl++   Ctrl+-");
        QCOMPARE(key("workspace.new"), "Ctrl+Shift+N");
        QCOMPARE(key("workspace.next"), "Ctrl+Shift+↓");
        QCOMPARE(key("help.show"), "Ctrl+F1");
        QTest::qWait(150);
        const QPointF first = item("key-workspace.new")->mapToScene({}), last = item("key-help.show")->mapToScene({});
        QVERIFY(item("key-全选")->mapToScene({}).y() < first.y() && first.y() < last.y());
        shot("help-terminal");

        press(kOpen);  // 再按一次关闭
        QTRY_VERIFY(!open());
        QTRY_VERIFY(findView());
        press(kOpen);
        QTRY_VERIFY(open());
        QTRY_VERIFY(!view_->hasActiveFocus());
        press("Esc");
        QTRY_VERIFY(!open());
        QTRY_VERIFY(findView());
        press(kOpen);
        QTRY_VERIFY(open());
        QTest::qWait(100);
        QTest::mouseClick(win_, Qt::LeftButton, {}, {300, win_->height() - 8});  // 点击外面
        QTRY_VERIFY(!open());

        // “...”菜单里的一项，后面写着按键
        press("Ctrl+Shift+P");
        QTRY_VERIFY(item("action-help.show"));
        QTest::qWait(150);
        shot("help-menu");
        click("action-help.show");
        QTRY_VERIFY(open() && !item("modMenu"));

        // 用户改过的快捷键，正显示着也跟着变
        QCOMPARE(key("panel.maximize"), "Ctrl+Shift+M");
        write("triggers.json", R"([{ "on": "key:ctrl+f3", "call": "panel.maximize" }])");
        QTRY_COMPARE(key("panel.maximize"), "Ctrl+F3");
        QVERIFY(QFile::remove(config() + "/triggers.json"));
        QTRY_COMPARE(key("panel.maximize"), "Ctrl+Shift+M");
        press("Esc");
        QTRY_VERIFY(findView());
        QCOMPARE(problem(), QString());
    }

    // 什么都没有写的 mod，写错的，以及点击列表不改变当前的 mod
    void otherMods() {
        installMod("plain", "\"area\": \"right\"", "Panel { focusItem: a; Item { id: a; objectName: \"plain\"; anchors.fill: parent } }\n");
        installMod("odd", "\"area\": \"right\", \"description\": \"奇怪的\"",
                   "Panel {\n  focusItem: b\n  property bool more: false\n"
                   "  shortcuts: [1, null, { text: 'x' }, { keys: more ? 'F9' : 'F8', text: '做一件事' }]\n"
                   "  Item { id: b; objectName: \"odd\"; anchors.fill: parent; Keys.onSpacePressed: parent.more = true }\n}\n");
        QTRY_VERIFY(api()->catalog()->mod("plain") && api()->catalog()->mod("odd"));
        api()->open("plain");
        QTRY_VERIFY(item("plain") && item("plain")->hasActiveFocus());
        press(kOpen);
        QTRY_VERIFY(open());
        QCOMPARE(textOf("helpTitle"), "plain");
        QVERIFY(!shown("helpAbout"));
        QCOMPARE(rows(), 0);
        press("Esc");
        QTRY_VERIFY(!open());

        api()->open("odd");
        QTRY_VERIFY(item("odd") && item("odd")->hasActiveFocus());
        QCOMPARE(problem(), QString());
        click("row-" + current());  // 列表不拿走键盘
        press(kOpen);
        QTRY_VERIFY(open());
        QCOMPARE(textOf("helpTitle"), "odd");
        QCOMPARE(textOf("helpAbout"), "奇怪的");
        QCOMPARE(rows(), 1);
        QCOMPARE(key("做一件事"), "F8");
        press("Esc");
        QTRY_VERIFY(!open());
        QTRY_VERIFY(item("odd")->hasActiveFocus());
        press("Space");
        press(kOpen);
        QTRY_VERIFY(open());
        QCOMPARE(key("做一件事"), "F9");
        press("Esc");
        QTRY_VERIFY(!open());
        for (const char* mod : {"plain", "odd"}) {
            clickBar(mod, "closePanel");
            QTRY_VERIFY(!item(mod));
        }
    }

    // 只有 cerdr 自己的。关掉以后回到新建的界面，其它盖在它上面的也是
    void noWorkspace() {
        while (!current().isEmpty()) {
            const QString last = current();
            workspaces_->current()->close();
            QTRY_VERIFY(current() != last || !question().isEmpty());
            if (!question().isEmpty()) agree();
            QTRY_VERIFY(current() != last);
        }
        const auto menu = [this] { return shown("newWorkspace") && item("newWorkspace")->hasActiveFocus(); };
        QTRY_VERIFY(menu());
        press(kOpen);
        QTRY_VERIFY(open());
        QVERIFY(!shown("helpMod") && !shown("newWorkspace"));
        QCOMPARE(key("workspace.new"), "Ctrl+Shift+N");
        QTest::qWait(150);
        shot("help-no-workspace");
        press("Esc");
        QTRY_VERIFY(!open() && menu());
        press(kOpen);
        QTRY_VERIFY(open());
        press(kOpen);
        QTRY_VERIFY(!open() && menu());
        press("Ctrl+Shift+L");
        QTRY_VERIFY(shown("layoutList") && !shown("newWorkspace"));
        press(kOpen);  // 换成它，下面仍然只有新建的界面
        QTRY_VERIFY(open() && !item("layoutList"));
        press("Esc");
        QTRY_VERIFY(!open() && menu());
        press("Ctrl+Shift+N");
        QTest::qWait(200);
        QTRY_VERIFY(menu());  // 电脑忙时要多等一会儿
        QCOMPARE(items("newWorkspace").size(), 1);

        // 盖着时新建了工作区，都关掉
        press(kOpen);
        QTRY_VERIFY(open());
        workspaces_->create({{"folder", QDir::currentPath()}});
        QTRY_VERIFY(!current().isEmpty() && findView());
        QVERIFY(!item("help") && !item("newWorkspace"));
    }

    // 窗口很矮时可以滚动
    void scrolls() {
        engine_.reset();
        size_ = {700, 420};
        openWindow();
        press(kOpen);
        QTRY_VERIFY(open());
        QTest::qWait(150);
        const QQuickItem* list = item("helpList");
        const QRectF box = list->mapRectToScene(QRectF(0, 0, list->width(), list->height()));
        QVERIFY(box.top() >= 24 && box.bottom() <= win_->height() - 24);
        const auto at = [&] { return list->property("contentY").toReal(); };
        const qreal end = list->property("contentHeight").toReal() - list->height();
        QVERIFY(end > 50 && list->height() > 250);
        QCOMPARE(at(), 0.0);
        const auto mark = [&] {  // 滚动条，与列表在同一个地方
            for (QQuickItem* i : list->parentItem()->childItems())
                if (QString(i->metaObject()->className()).startsWith("ScrollMark")) return i;
            return static_cast<QQuickItem*>(nullptr);
        };
        QVERIFY(mark() && mark()->isVisible() && mark()->y() == list->y());
        shot("help-small");
        press("Down");
        QTRY_COMPARE(at(), 28.0);
        press("PgDown");
        press("PgDown");
        QTRY_COMPARE(at(), end);
        QVERIFY(qAbs(mark()->y() + mark()->height() - list->y() - list->height()) < 1);
        QVERIFY(item("key-help.show")->mapToScene({0, item("key-help.show")->height()}).y() <= win_->height() - 24);
        press("PgUp");
        press("PgUp");
        press("Up");
        QTRY_COMPARE(at(), 0.0);
        const QPointF middle(win_->width() / 2, win_->height() / 2);
        QWheelEvent wheel(middle, win_->mapToGlobal(middle), {}, {0, -240}, Qt::NoButton, {}, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(win_, &wheel);
        QTRY_VERIFY(at() > 0);
        press("Esc");
        QTRY_VERIFY(!open());
        engine_.reset();
        size_ = {1200, 720};
        openWindow();
    }

    void terminalKeys() {
        QTRY_VERIFY(!offered().isEmpty());  // 窗口刚重新打开
        QStringList left = offered();
        const auto use = [&](const char* keys) {
            QVERIFY2(left.removeOne(keys), keys);
            press(keys);
        };
        QClipboard* clip = QGuiApplication::clipboard();
        type("seq -f line-%g 300");
        QTRY_VERIFY(shows("line-300"));
        use("Ctrl+Shift+A");
        QTest::qWait(100);
        use("Ctrl+Shift+C");
        QTRY_VERIFY(clip->text().contains("line-1\n") && clip->text().contains("line-300"));
        clip->setText("echo $((40+2))x");
        use("Ctrl+Shift+V");
        press("Enter");
        QTRY_VERIFY(shows("\n42x"));
        const qreal bottom = view_->scrollPosition();
        use("Shift+PgUp");
        QTRY_VERIFY(view_->scrollPosition() < bottom);
        use("Shift+PgDown");
        QTRY_COMPARE(view_->scrollPosition(), bottom);
        const auto size = [this] { return api()->theme()->terminalFontSize(); };
        const qreal before = size();
        use("Ctrl++");
        QTRY_VERIFY(size() > before);
        use("Ctrl+-");
        QTRY_COMPARE(size(), before);
        // 鼠标点击在 terminal_test 中；测试时没有“刚才选中的文字”
        QVERIFY(left.removeOne("Ctrl+Click") && left.removeOne("Shift+Ins"));
        QCOMPARE(left, QStringList());

        run("sleep 1; exit 7");  // 结束以后只能重新运行
        QTRY_COMPARE(offered(), QStringList("Enter"));
        press("Enter");
        QTRY_VERIFY(offered() != QStringList("Enter"));  // 正在重新运行
    }

    void noteKeys() {
        api()->open("note");
        QTRY_VERIFY(item("note") && item("note")->property("loaded").toBool() && item("note")->hasActiveFocus());
        const auto editing = [this] { return item("note")->property("editing").toBool(); };
        QCOMPARE(offered(), QStringList("e"));  // 还没有内容，不能查找
        press("e");
        QTRY_VERIFY(editing() && item("noteText")->hasActiveFocus());
        QCOMPARE(offered(), QStringList("Esc"));
        for (const char c : QByteArray("some words")) QTest::keyClick(win_, c);
        press("Esc");
        QTRY_VERIFY(!editing());
        QCOMPARE(offered(), QStringList({"e", "Ctrl+F"}));
        QTRY_COMPARE(askPage("notePage", "document.getElementById('reader').textContent").toString().trimmed(), "some words");
        press("Ctrl+F");
        QTRY_VERIFY(shown("webFind"));
        press("Esc");
        QTRY_VERIFY(!shown("webFind"));
        QTest::qWait(100);
        press("e");
        QTRY_VERIFY(editing());
    }
};

CERDR_TEST_MAIN(HelpTest)
#include "help_test.moc"
