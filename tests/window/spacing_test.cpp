// 间距、圆角、背景图片和透明：面板怎样分开，后面露出什么。
#include <QPainter>

#include "theme.h"
#include "window_test.h"

class SpacingTest : public WindowTest {
    Q_OBJECT
    CerdrApi* api() const { return CerdrApi::of(engine_.get()); }
    Theme* theme() const { return api()->theme(); }
    bool rounds() const { return win_->rendererInterface()->graphicsApi() != QSGRendererInterface::Software; }
    QImage grab() const { return screenshot().convertToFormat(QImage::Format_RGB32); }
    QRect rectOf(const QQuickItem* i) const { return i->mapRectToScene(i->boundingRect()).toRect(); }
    // 面板的整个范围，包括标题栏
    QQuickItem* slotOf(QQuickItem* inside) const {
        while (inside && !inside->inherits("QQuickRootItem") && !inside->property("bare").isValid()) inside = inside->parentItem();
        return inside;
    }
    static bool near(QColor a, QColor b, int off = 3) {
        return qAbs(a.red() - b.red()) <= off && qAbs(a.green() - b.green()) <= off && qAbs(a.blue() - b.blue()) <= off;
    }
    // color 盖在 behind 上一次得到的颜色
    static QColor over(QColor color, QColor behind) {
        const auto mix = [&](int a, int b) { return qRound(a * color.alphaF() + b * (1 - color.alphaF())); };
        return QColor(mix(color.red(), behind.red()), mix(color.green(), behind.green()), mix(color.blue(), behind.blue()));
    }
    void picture(const QString& path, QColor left, QColor right, QSize size = {400, 200}) const {
        QImage image(size, QImage::Format_RGB32);
        image.fill(left);
        QPainter(&image).fillRect(size.width() / 2, 0, size.width() / 2, size.height(), right);
        QDir().mkpath(QFileInfo(config() + '/' + path).path());
        QVERIFY(image.save(config() + '/' + path));
    }
    void writeJson(const QString& path, QString text) const { write(path, text.replace('\'', '"')); }  // 其中的引号写成 '
    void use(const QString& layout, const QString& theme = "{}") {
        writeJson("settings.json", QString("{ 'layout': '%1', 'theme': %2 }").arg(layout, theme));
        QTRY_COMPARE(api()->layout()["id"].toString(), layout);
    }
    void second() {  // 右边再打开一个面板
        if (item("notes")) return;
        installMod("notes", "\"area\": \"right\"", "Panel { Item { objectName: \"notes\"; anchors.fill: parent } }");
        QTRY_VERIFY(api()->catalog()->mod("notes"));
        api()->open("notes");
        QTRY_VERIFY(item("notes") && item("notes")->width() > 100);
        QTest::qWait(100);
    }

private slots:
    void init() {
        QTRY_VERIFY(!current().isEmpty());
        use("main");
        QTRY_COMPARE(theme()->gap(), 0);
        QTRY_VERIFY(findView());
        second();
    }

    void spacing() {
        QTest::mouseMove(win_, {600, 500});
        QTest::qWait(700);
        QQuickItem *const left = slotOf(view_), *const right = slotOf(item("notes")), *const list = slotOf(item("group")), *const agents = slotOf(item("noAgents"));
        QVERIFY(left && right && list && agents && left != right && list != agents);
        const QRect before = rectOf(left);
        QCOMPARE(rectOf(right).left() - before.right(), 2);  // 中间是一条线
        QCOMPARE(grab().pixelColor(before.right() + 1, 300), theme()->border());
        QCOMPARE(rectOf(list).left(), 0);

        use("main", "{ 'gap': 10, 'radius': 12, 'canvas': '#ff00ff' }");
        QTRY_COMPARE(theme()->gap(), 10);
        QTRY_COMPARE(rectOf(right).left() - rectOf(left).right(), 11);
        QCOMPARE(rectOf(list).topLeft(), QPoint(10, 10));
        QCOMPARE(rectOf(agents).top() - rectOf(list).bottom(), 11);
        QCOMPARE(rectOf(agents).bottom(), win_->height() - 11);
        QCOMPARE(rectOf(right).right(), win_->width() - 11);
        QCOMPARE(rectOf(left).left() - rectOf(list).right(), 11);  // 自带的 layout 在这里不画线，间距仍然有
        QImage image = grab();
        const QColor canvas("#ff00ff");
        for (const QQuickItem* slot : {left, right, list, agents}) {
            const QRect r = rectOf(slot);
            QCOMPARE(image.pixelColor(r.left() - 1, r.center().y()), canvas);
            QVERIFY(near(image.pixelColor(r.left(), r.center().y()), theme()->border()));
            QVERIFY(near(image.pixelColor(r.center().x(), r.bottom()), theme()->border()));
            for (const QPoint& corner : {r.topLeft(), r.topRight(), r.bottomLeft(), r.bottomRight()})
                QCOMPARE(image.pixelColor(corner) == canvas, rounds());
        }
        shot("spacing");

        // 间距中任何一处都能拖动
        const QPoint from(rectOf(left).right() + 2, 300);
        const int width = rectOf(left).width();
        QTest::mouseMove(win_, from);
        QTRY_COMPARE(win_->cursor().shape(), Qt::SplitHCursor);
        QTest::mousePress(win_, Qt::LeftButton, {}, from);
        for (int i = 1; i <= 10; ++i) QTest::mouseMove(win_, from - QPoint(10 * i, 0));
        shot("spacing-dragging");
        QTest::mouseRelease(win_, Qt::LeftButton, {}, from - QPoint(100, 0));
        QTRY_VERIFY(qAbs(rectOf(left).width() - (width - 100)) <= 2);
        QTest::qWait(300);  // 后台的应答不会让它再移动
        QVERIFY2(qAbs(rectOf(left).width() - (width - 100)) <= 2, qPrintable(QString::number(rectOf(left).width() - width)));

        // 去掉以后与原来相同
        api()->call("layout.restore");
        use("main");
        QTRY_COMPARE(rectOf(left), before);
        QCOMPARE(rectOf(list).left(), 0);
        QVERIFY(!left->property("rounded").toBool());
        QVERIFY2(problem().isEmpty(), qPrintable(problem()));
    }

    // 透明的底色只叠一层，图片在全部面板后面
    void behind() {
        picture("layouts/pictures/work.png", "#ff0000", "#0000ff");
        picture("layouts/pictures/side.png", "#00ff00", "#00ff00");
        const QString json = "{"
            "'theme': { 'gap': 10, 'background': '#20202080', 'sidebar': '#40404080' },"
            "'window': { 'row': [{ 'function': 'workspace.list', 'size': 250, 'image': 'side.png' },"
            "{ 'column': [{ 'function': 'mod.bar', 'size': 34 }, { 'content': true }] }], 'image': 'none.png' },"
            "'workspace': { 'row': [{ 'function': 'terminal.open', 'open': true }, { 'other': true, 'size': 0.5 }], 'image': 'work.png', 'fit': 'stretch' } }";
        writeJson("layouts/pictures/layout.json", json);
        use("pictures");
        QTRY_COMPARE(theme()->gap(), 10);
        QTRY_VERIFY(!api()->catalog()->problems().isEmpty());
        QVERIFY2(problem().contains("none.png"), qPrintable(problem()));
        writeJson("layouts/pictures/layout.json", QString(json).remove(", 'image': 'none.png'"));  // 底部的提示会盖住要看的地方
        QTRY_VERIFY(api()->catalog()->problems().isEmpty());
        win_->setProperty("problem", "");
        const QColor half("#80202020"), side("#80404040");
        QCOMPARE(theme()->background(), half);
        QCOMPARE(theme()->popup().alpha(), 255);
        QQuickItem *const left = slotOf(view_), *const right = slotOf(item("notes")), *const list = slotOf(item("group"));
        const auto in = [&](const QQuickItem* slot, int dy) {  // 靠近右下角，没有文字
            const QRect r = rectOf(slot);
            return grab().pixelColor(r.right() - 20, r.bottom() - dy);
        };
        const QString all = "左 %1 右 %2 列表 %3";
        const auto now = [&] { return all.arg(in(left, 20).name(), in(right, 20).name(), in(list, 200).name()); };
        QTRY_VERIFY2(near(in(left, 20), over(half, "#ff0000")), qPrintable(now()));
        QTRY_VERIFY2(near(in(right, 20), over(half, "#0000ff")), qPrintable(now()));
        QTRY_VERIFY2(near(in(list, 200), over(side, "#00ff00")), qPrintable(now()));
        // 标题栏，间距
        QCOMPARE(grab().pixelColor(rectOf(left).left() + 1, rectOf(left).top() + 3), over(side, "#ff0000"));
        QCOMPARE(grab().pixelColor(rectOf(left).right() + 2, 300), QColor("#ff0000"));
        QCOMPARE(grab().pixelColor(3, 300), theme()->canvas());
        shot("pictures");

        // 程序自己指定的颜色仍然不透明
        type("printf '\\033[2J\\033[H\\033[48;2;1;2;3m          \\033[0m'\r");
        const auto cell = [&] { return grab().pixelColor(view_->mapToScene(view_->cellRect(4, 0).center()).toPoint()); };
        QTRY_COMPARE(cell(), QColor("#010203"));

        // 放大一个时，透过它看不到别的面板；菜单不透明
        clickBar("notes", "maximize");
        QTRY_VERIFY(!left->isVisible());
        QTRY_VERIFY2(near(in(right, 20), over(half, "#0000ff")), qPrintable(now()));
        clickBar("notes", "maximize");
        QTRY_VERIFY(left->isVisible());
        QTest::keyClick(win_, Qt::Key_P, kCtrlShift);
        QTRY_VERIFY(item("modFilter"));
        QTest::qWait(150);
        shot("pictures-menu");
        QVERIFY(grab().pixelColor(rectOf(item("modFilter")).left() - 3, rectOf(item("modFilter")).center().y()) == theme()->popup());
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("modFilter"));

        // 换一张同名的图片，立即更新
        picture("layouts/pictures/work.png", "#ffff00", "#ffff00");
        QTRY_VERIFY2(near(in(left, 20), over(half, "#ffff00")), qPrintable(now()));

        // 换走以后没有留下
        use("main");
        QTRY_COMPARE(in(left, 20), QColor("#1e1e1e"));
    }

    // fit：图片 400×200，显示在 400 多宽、600 多高的地方
    void fits_data() {
        QTest::addColumn<QString>("fit");
        QTest::addColumn<bool>("top");   // 最上面有没有图片
        QTest::addColumn<bool>("mixed");  // 左边四分之一处与右边四分之三处不同
        QTest::newRow("cover") << "cover" << true << true;
        QTest::newRow("contain") << "contain" << false << true;
        QTest::newRow("stretch") << "stretch" << true << true;
        QTest::newRow("tile") << "tile" << true << true;
    }
    void fits() {
        QFETCH(QString, fit);
        QFETCH(bool, top);
        QFETCH(bool, mixed);
        picture("layouts/fit.png", "#ff0000", "#0000ff");
        writeJson("layouts/fit-" + fit + ".json", QString("{ 'theme': { 'background': '#00000000', 'canvas': '#00ff00' },"
            "'workspace': { 'row': [{ 'function': 'terminal.open', 'open': true }, { 'other': true, 'size': 0.45, 'image': 'fit.png', 'fit': '%1' }] } }").arg(fit));
        use("fit-" + fit);
        const QQuickItem* slot = item("notes");
        const auto at = [&](double x, double y) {
            const QRect r = rectOf(slot);
            return grab().pixelColor(r.left() + int(r.width() * x), r.top() + int(r.height() * y));
        };
        QTRY_VERIFY(at(0.5, 0.45) != QColor("#00ff00"));
        shot(("fit-" + fit).toUtf8().constData());
        QCOMPARE(at(0.25, 0.02) != QColor("#00ff00"), top);
        QCOMPARE(at(0.25, 0.5) != at(0.75, 0.5), mixed);
        QVERIFY2(problem().isEmpty(), qPrintable(problem()));
    }

    // 一个工作区也没有时，右边仍然有工作区的背景图片，“新建”菜单后面只盖一层半透明的
    void emptyWindow() {
        const auto closeAll = [&] {
            while (workspaces_->count() > 0) {
                const int before = workspaces_->count();
                api()->link()->request("workspace.close", {{"workspace", current()}}, nullptr);
                QTRY_VERIFY(workspaces_->count() < before);
            }
            QTRY_VERIFY(current().isEmpty());
            QTest::qWait(300);
        };
        picture("layouts/empty/work.png", "#ff0000", "#0000ff");
        writeJson("layouts/empty/layout.json", "{ 'theme': { 'gap': 10 }, 'workspace': { 'row': [{ 'function': 'terminal.open', 'open': true }], 'image': 'work.png', 'fit': 'stretch' } }");
        use("empty");
        closeAll();
        const QRect area = rectOf(item("noWorkspace"));
        QVERIFY(area.width() > 400);
        const QColor base = theme()->background();
        const auto at = [&](double x) { return grab().pixelColor(area.left() + int(area.width() * x), area.bottom() - 30); };
        const auto veiled = [&](QColor behind) { QColor c = base; c.setAlphaF(0.6f); return over(c, behind); };
        QTRY_VERIFY2(near(at(0.1), veiled("#ff0000"), 3), qPrintable(at(0.1).name()));
        QVERIFY2(near(at(0.9), veiled("#0000ff"), 3), qPrintable(at(0.9).name()));
        shot("empty");
        // 没有图片时是面板的底色，不是间距中的颜色
        use("main", "{ 'gap': 10 }");
        QTRY_VERIFY2(near(at(0.1), base, 1), qPrintable(at(0.1).name()));
        use("main");
        workspaces_->create({{"folder", QDir::currentPath()}});
        QTRY_VERIFY(!current().isEmpty());
        QTRY_VERIFY(findView());
    }

    // 截图供人查看：设置 CERDR_SHOTS。默认是示例 layout，CERDR_TEST_LAYOUT 可以指定别的文件夹，
    // CERDR_TEST_MODS 是其中有几个 mod 的文件夹，供它使用
    void looks() {
        if (qEnvironmentVariableIsEmpty("CERDR_SHOTS")) QSKIP("没有设置 CERDR_SHOTS");
        if (const QString mods = qEnvironmentVariable("CERDR_TEST_MODS"); !mods.isEmpty()) copyTree(mods, "mods");
        copyTree(qEnvironmentVariable("CERDR_TEST_LAYOUT", CERDR_EXAMPLES "/layouts/night"), "layouts/shown");
        use("shown");
        const QString first = current();
        for (const char* fields : {"state=working:progress=68:app=claude-code:msg=5q2j5Zyo5L+u5pS5IDMg5Liq5paH5Lu2", "state=blocked:kind=permission:app=claude-code:msg=6L+Q6KGMIG5wbSB0ZXN0"}) {
            const QString before = current();
            workspaces_->create({{"command", report(fields) + "cat"}, {"folder", QDir::currentPath()}});
            QTRY_VERIFY(current() != before && !workspaces_->current()->status()["state"].toString().isEmpty());
        }
        workspace(first)->select();
        QTRY_VERIFY(findView());
        type("printf '\\033[31mred \\033[32mgreen \\033[33myellow \\033[34mblue \\033[0m中文文字 plain\\n'; git log --oneline | head -5\r");
        QTRY_VERIFY2(shows("中文文字 plain"), qPrintable(view_ ? view_->plainText().trimmed().left(600) : "没有终端"));
        api()->call("diff.view", {{"repo", QDir::currentPath()}});
        QTRY_VERIFY(item("changes"));
        QTest::qWait(1500);
        shot("looks-review");
        QTest::keyClick(win_, Qt::Key_P, kCtrlShift);
        QTRY_VERIFY(item("modFilter"));
        QTest::qWait(150);
        shot("looks-menu");
        QTest::keyClick(win_, Qt::Key_Escape);
        press("Ctrl+Shift+B");
        QTRY_VERIFY(item("create") && item("create")->isVisible());
        QTest::mouseMove(win_, middle("number-" + workspaces_->order().constLast()->id()));
        QTest::qWait(300);
        shot("looks-fold");
        QTest::mouseMove(win_, {700, 400});
        press("Ctrl+Shift+B");
    }
};

CERDR_TEST_MAIN(SpacingTest)
#include "spacing_test.moc"
