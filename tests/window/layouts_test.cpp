// 切换 layout：列表，已经打开的工作区跟着换，缺少的 mod 怎样安装。
#include <QProcess>
#include <algorithm>

#include "look.h"
#include "window_test.h"

class LayoutsTest : public WindowTest {
    Q_OBJECT
    CerdrApi* api() const { return CerdrApi::of(engine_.get()); }
    Catalog* catalog() const { return api()->catalog(); }
    QString layout() const { return api()->layout()["id"].toString(); }
    QVariantMap about(const QString& id) const {
        for (const QVariant& l : api()->layouts())
            if (l.toMap()["id"] == id) return l.toMap();
        return {};
    }
    bool shown(const QString& name) const { return item(name) && item(name)->isVisible(); }
    QRectF rectOf(const QString& name) const { return item(name)->mapRectToScene(item(name)->boundingRect()); }
    QString missingText() const {
        QStringList all{textOf("missingTitle")};
        for (QQuickItem* about : items("missingAbout"))
            for (const QQuickItem* line : about->childItems()) all.append(line->property("text").toString());
        return all.join('\n');
    }
    void openList() {
        QTest::keyClick(win_, Qt::Key_L, kCtrlShift);
        QTRY_VERIFY2(shown("layoutList") && shown("layoutRow-main"), qPrintable(problem()));
        QTRY_VERIFY(item("layoutRow-main")->height() > 20 && item("layoutKeys")->hasActiveFocus());
        QTest::qWait(50);  // 下一帧才排好位置
    }
    void use(const QString& id) {
        if (layout() == id) return;
        QTRY_VERIFY(!about(id).isEmpty());
        api()->call("layout.use", {{"name", id}});
        QTRY_COMPARE(layout(), id);
    }
    // 等对话框出现，并且排好位置、得到键盘焦点。焦点稍后才到，这之前的按键仍然送进终端
    void waitMissing() {
        QTRY_VERIFY(shown("missing"));
        QTRY_VERIFY(win_->activeFocusItem() && win_->activeFocusItem()->isAncestorOf(item("missing")));
        QTest::qWait(50);
    }
    // 把一个目录变成 git 仓库，返回它的路径
    QString repo(const QString& name) {
        const QString folder = dir_.path() + '/' + name;
        for (const QStringList& args : {QStringList{"init", "-q"}, {"add", "-A"},
                                        {"-c", "user.name=test", "-c", "user.email=test@example.com", "commit", "-q", "-m", "一次提交"}}) {
            QProcess git;
            git.setWorkingDirectory(folder);
            git.start("git", args);
            if (!git.waitForFinished() || git.exitCode() != 0) qWarning() << git.readAllStandardError();
        }
        return folder;
    }

private slots:
    void init() {
        QTRY_VERIFY(!current().isEmpty());
        use("main");
        QTRY_VERIFY(findView());
    }

    // 右上角的几个列表：在外面点左键或右键都关闭，下面的界面收不到
    void besideLists() {
        for (const auto& [function, inside] : {std::pair{"mod.menu", "modFilter"}, {"layout.choose", "layoutKeys"}, {"style.adjust", "styleKeys"}})
            for (const Qt::MouseButton button : {Qt::LeftButton, Qt::RightButton}) {
                api()->call(function);
                QTRY_VERIFY(item(inside) && item(inside)->hasActiveFocus());
                QTest::qWait(50);
                QTest::mouseClick(win_, button, {}, view_->mapToScene({60, 300}).toPoint());
                QTRY_VERIFY2(!item(inside), qPrintable(QString("%1 %2").arg(function).arg(button)));
                QTRY_VERIFY(view_->hasActiveFocus());
            }
    }

    void list() {
        write("layouts/below.json", "{ \"title\": \"下方\", \"workspace\": { \"column\": [{ \"function\": \"terminal.open\", \"open\": true }, { \"other\": true, \"size\": 300 }] } }");
        write("layouts/bad.json", "{ 1 }");
        QTRY_COMPARE(api()->layouts().size(), 3);
        api()->call("terminal.open");
        QTRY_COMPARE(workspaces_->current()->panels()->count(), 2);
        installMod("notes", "\"area\": \"right\"", "Panel { Rectangle { objectName: \"notes\"; anchors.fill: parent; color: \"#335577\" } }");
        QTRY_VERIFY(api()->catalog()->mod("notes"));
        api()->open("notes");
        QTRY_VERIFY(shown("notes"));
        QTRY_VERIFY(rectOf("notes").left() > 600);
        QList<QObject*> before = workspaces_->current()->panels()->items();

        openList();
        QCOMPARE(textOf("about-bad").isEmpty(), false);
        QVERIFY(!shown("about-main"));
        shot("layouts");
        // 键盘：现在用的选中，写错的不能选
        QTest::keyClick(win_, Qt::Key_Down);
        QTest::keyClick(win_, Qt::Key_Return);
        QVERIFY(shown("layoutList"));
        QCOMPARE(layout(), QString("main"));
        QTest::keyClick(win_, Qt::Key_Down);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_COMPARE(layout(), QString("below"));
        QTRY_VERIFY(!item("layoutList"));
        QTRY_VERIFY(rectOf("notes").top() > 300 && rectOf("notes").left() < 300);
        QCOMPARE(workspaces_->current()->panels()->items(), before);  // 面板还是原来的
        QTRY_VERIFY(win_->activeFocusItem() && !problem().contains("layout"));
        shot("layouts-below");

        // 鼠标，以及再按一次快捷键关闭
        openList();
        click("layoutRow-main");
        QTRY_COMPARE(layout(), QString("main"));
        QTRY_VERIFY(rectOf("notes").left() > 600 && rectOf("notes").top() < 100);
        openList();
        QTest::keyClick(win_, Qt::Key_L, kCtrlShift);
        QTRY_VERIFY(!item("layoutList"));
        openList();
        QTest::mouseClick(win_, Qt::LeftButton, {}, {300, 600});  // 别处
        QTRY_VERIFY(!item("layoutList"));

        openList();
        QTRY_VERIFY2(item("layoutKeys")->hasActiveFocus(), qPrintable(win_->activeFocusItem() ? win_->activeFocusItem()->objectName() + win_->activeFocusItem()->metaObject()->className() : "没有"));
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("layoutList"));
        QVERIFY2(problem().isEmpty(), qPrintable(problem()));
        api()->call("layout.use", {{"name", "none"}});
        QTRY_VERIFY(problem().contains("none"));
        win_->setProperty("problem", "");
        workspaces_->closeNow(workspaces_->current());
        QTRY_VERIFY(item("newWorkspace"));
        QTest::keyClick(win_, Qt::Key_T, kCtrlShift);
        QTRY_VERIFY(findView());
    }

    // 正在使用的 layout 的参数，从列表中的“调整…”打开，改了立即生效，界面不关
    void options() {
        const QString folder = dir_.path() + "/config/layouts/family";
        QVERIFY(QDir().mkpath(folder));
        write("layouts/family/Mark.qml", "import QtQuick\nimport Cerdr\nPanel { id: root; property int loads: 0; Component.onCompleted: ++loads\n"
              "Rectangle { objectName: \"mark\"; property int loads: root.loads; width: root.options.wide; height: 4; color: root.options.tint } }");
        write("layouts/family/layout.json", QString(
            "{ 'title': '一套', "
            "'options': { "
            "'time': { 'type': 'string', 'values': ['黑夜', '白天'], 'default': '黑夜', 'description': '背景' }, "
            "'agents': { 'type': 'bool', 'default': true, 'description': 'agent 单独列成一个表' }, "
            "'size': { 'type': 'int', 'default': 14, 'min': 10, 'max': 18, 'description': '界面的字号' }, "
            "'tint': { 'type': 'color', 'default': '#c9a961', 'description': '强调色' }, "
            "'code': { 'type': 'font', 'fixed': true, 'default': 'monospace', 'description': '终端的字体' }, "
            "'many': { 'type': 'string', 'values': ['一个很长的选项', '另一个很长的选项', '第三个很长的选项'], 'default': '一个很长的选项', 'description': '很长的' } "
            "}, "
            "'theme': { 'base': { '$time': { '黑夜': 'night', '白天': 'light' } }, 'fontSize': '$size', 'accent': '$tint', 'terminalFont': '$code' }, "
            "'window': { 'row': [{ 'column': [{ 'function': 'workspace.list' }, { '$agents': { 'true': { 'function': 'agent.list' } } }], 'size': 250 }, "
            "{ 'column': [{ 'function': 'mod.bar', 'size': 34 }, { 'content': true }] }] }, "
            "'panel': [{ 'function': 'panel.bar' }, { 'effect': 'Mark.qml', 'options': { 'wide': '$size', 'tint': '$tint' } }] }").replace('\'', '"'));
        QTRY_VERIFY(!about("family").isEmpty());
        QVERIFY2(about("family")["problem"].toString().isEmpty(), qPrintable(about("family")["problem"].toString()));
        openList();
        QVERIFY(!shown("adjust-family") && !shown("adjust-main"));  // 只能调整正在使用的
        click("layoutRow-family");
        QTRY_COMPARE(layout(), QString("family"));
        QTRY_VERIFY(!item("layoutList"));
        Theme* theme = api()->theme();
        QVERIFY(theme->dark());
        QTRY_VERIFY(shown("noAgents"));
        QTRY_VERIFY(item("mark"));
        QCOMPARE(item("mark")->width(), 14.0);

        openList();
        QTest::qWait(50);
        checkPicture();
        shot("layout-adjust");
        QVERIFY(!item("optionRow-time") && !shown("adjust-main"));  // 列表中没有参数，不会越来越长
        click("adjust-family");
        QTRY_VERIFY(shown("optionRow-many"));
        QVERIFY(!shown("layoutRow-family"));
        QTRY_VERIFY(item("optionKeys")->hasActiveFocus());
        QTest::qWait(50);
        checkPicture();
        shot("layout-options");
        // 次序与文件中的相同
        QList<double> tops;
        for (const char* name : {"optionRow-time", "optionRow-agents", "optionRow-size", "optionRow-tint", "optionRow-code", "optionRow-many"}) tops.append(rectOf(name).top());
        QVERIFY(std::ranges::is_sorted(tops));
        QQuickItem* list = item("layoutList");
        const auto value = [&](const QString& id) {
            for (const QVariant& o : api()->layout()["options"].toList())
                if (o.toMap()["id"] == id) return o.toMap()["value"];
            return QVariant();
        };
        const auto inside = [&](const QString& row, const QString& name) -> QQuickItem* {
            for (QQuickItem* one : items(name))
                if (item("optionRow-" + row)->isAncestorOf(one) && one->isVisible()) return one;
            return nullptr;
        };
        const auto press = [&](QQuickItem* what) { QTest::mouseClick(win_, Qt::LeftButton, {}, what->mapToScene({what->width() / 2, what->height() / 2}).toPoint()); };

        // 鼠标
        click("option-time-1");
        QTRY_VERIFY(!theme->dark());
        QCOMPARE(value("time").toString(), QString("白天"));
        QCOMPARE(item("layoutList"), list);
        QTest::qWait(50);
        shot("layout-options-day");
        press(inside("agents", "optionCheck"));
        QTRY_VERIFY(!shown("noAgents"));
        press(item("optionRow-agents"));  // 点整行也可以
        QTRY_VERIFY(shown("noAgents"));
        QQuickItem* handle = inside("size", "sliderHandle");
        const QPoint from = handle->mapToScene({6, 6}).toPoint();
        QTest::mousePress(win_, Qt::LeftButton, {}, from);
        QTest::mouseMove(win_, from + QPoint(30, 0));
        QTest::mouseMove(win_, from + QPoint(90, 0));
        QTRY_COMPARE(inside("size", "sliderValue")->property("now").toString(), QString("18"));
        QCOMPARE(theme->fontSize(), 14);  // 放开以后才改
        QTest::mouseRelease(win_, Qt::LeftButton, {}, from + QPoint(90, 0));
        QTRY_COMPARE(theme->fontSize(), 18);
        QTRY_COMPARE(item("mark")->width(), 18.0);
        QCOMPARE(item("mark")->property("loads").toInt(), 1);  // 效果没有重新加载
        QTest::qWait(50);
        // 数字也可以直接写：回车生效，超出范围的用最接近的，写得不对和按 Esc 时恢复
        const auto type = [&](const QString& row, const QString& name, const QString& text) {
            QQuickItem* field = inside(row, name);
            press(field);
            QTRY_VERIFY(field->hasActiveFocus());
            QMetaObject::invokeMethod(field, "selectAll");
            for (const QChar c : text) QTest::keyClick(win_, c.toLatin1());
            QCOMPARE(field->property("text").toString(), text);
        };
        const auto number = [&] { return inside("size", "sliderValue")->property("text").toString(); };
        QCOMPARE(number(), QString("18"));
        type("size", "sliderValue", "15");
        QCOMPARE(theme->fontSize(), 18);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_COMPARE(theme->fontSize(), 15);
        QTRY_VERIFY(item("optionKeys")->hasActiveFocus());
        type("size", "sliderValue", "99");
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_COMPARE(theme->fontSize(), 18);
        QTRY_COMPARE(number(), QString("18"));
        type("size", "sliderValue", "x");
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_COMPARE(number(), QString("18"));
        type("size", "sliderValue", "12");
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_COMPARE(number(), QString("18"));
        QVERIFY(shown("optionRow-size"));  // 只是不改，没有关掉
        type("size", "sliderValue", "16");
        press(inside("agents", "optionCheck"));  // 点到别处时也生效，两个都改了
        QTRY_COMPARE(theme->fontSize(), 16);
        QTRY_COMPARE(value("agents").toBool(), false);
        type("tint", "optionField", "#12");
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_COMPARE(inside("tint", "optionField")->property("text").toString(), QString("#c9a961"));
        type("tint", "optionField", "#33669980");
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_COMPARE(theme->property("accent").value<QColor>(), QColor(0x33, 0x66, 0x99, 0x80));
        QTRY_COMPARE(item("mark")->property("color").value<QColor>(), QColor(0x33, 0x66, 0x99, 0x80));
        QTRY_VERIFY(item("optionKeys")->hasActiveFocus());
        press(inside("many", "optionButton"));
        QTRY_COMPARE(items("menuItem").size(), 3);
        QTest::qWait(50);
        press(items("menuItem").at(2));
        QTRY_COMPARE(value("many").toString(), QString("第三个很长的选项"));
        QTRY_VERIFY(item("optionKeys")->hasActiveFocus());
        press(inside("code", "optionButton"));
        QTRY_VERIFY(items("menuItem").size() > 1);  // 默认的名称，以及这台电脑上等宽的字体
        QTest::qWait(50);
        shot("layout-options-fonts");
        const QString font = items("menuItem").at(1)->property("modelData").toMap()["text"].toString();
        QTest::keyClick(win_, Qt::Key_Down);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_COMPARE(value("code").toString(), font);
        QTRY_COMPARE(theme->property("terminalFont").toString(), font);

        // 键盘：上下键也选到参数，左右键改变，空格换成下一个
        QTRY_VERIFY(item("optionKeys")->hasActiveFocus());
        while (item("layoutOptions")->property("selected").toInt() > 0) QTest::keyClick(win_, Qt::Key_Up);
        QTest::keyClick(win_, Qt::Key_Left);
        QTRY_VERIFY(theme->dark());
        QTest::keyClick(win_, Qt::Key_Left);  // 已经是第一个
        QTest::keyClick(win_, Qt::Key_Down);
        QTest::keyClick(win_, Qt::Key_Space);
        QTRY_VERIFY(shown("noAgents"));
        QTest::keyClick(win_, Qt::Key_Down);
        QTest::keyClick(win_, Qt::Key_Left);
        QTRY_COMPARE(theme->fontSize(), 15);
        QTest::keyClick(win_, Qt::Key_Return);  // 直接写
        QTRY_VERIFY(inside("size", "sliderValue")->hasActiveFocus());
        QTest::keyClick(win_, '1');
        QTest::keyClick(win_, '3');
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_COMPARE(theme->fontSize(), 13);
        QTRY_VERIFY(item("optionKeys")->hasActiveFocus());
        QVERIFY(theme->dark());
        QVERIFY(item("layoutList"));
        QVERIFY2(problem().isEmpty(), qPrintable(problem()));

        // 用户自己的主题优先，这里说明
        QVERIFY(!shown("ownTheme"));
        write("settings.json", "{ \"layout\": \"family\", \"theme\": { \"accent\": \"#ff0000\" } }");
        QTRY_VERIFY(shown("ownTheme"));
        write("settings.json", R"({ "layout": "family" })");
        QTRY_VERIFY(!shown("ownTheme"));

        // 恢复默认：全部参数，没有改过时不能按
        QVERIFY(item("optionsReset")->isEnabled());
        shot("layout-options-changed");
        click("optionsReset");
        QTRY_VERIFY(!item("optionsReset")->isEnabled());
        QCOMPARE(theme->fontSize(), 14);
        QCOMPARE(value("time").toString(), QString("黑夜"));
        QCOMPARE(value("many").toString(), QString("一个很长的选项"));
        QCOMPARE(value("code").toString(), QString("monospace"));
        QTRY_VERIFY(shown("noAgents"));
        QVERIFY(item("layoutOptions"));
        // 键盘：最后是两个按钮，不能恢复时只有“关闭”
        for (int i = 0; i < 8; ++i) QTest::keyClick(win_, Qt::Key_Down);
        QVERIFY(item("optionsDone")->property("chosen").toBool());
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(!item("layoutList"));
        // 输入以后直接点到外面，也生效；从列表中按右键打开
        openList();
        QTest::keyClick(win_, Qt::Key_Right);
        QTRY_VERIFY(shown("optionRow-many"));
        QTest::qWait(50);
        type("size", "sliderValue", "17");
        QTest::mouseClick(win_, Qt::LeftButton, {}, {400, 600});
        QTRY_VERIFY(!item("layoutList"));
        QTRY_COMPARE(theme->fontSize(), 17);

        // 一个快捷键切换
        write("triggers.json", QString("[{ 'on': 'key:ctrl+shift+b', 'call': 'layout.set', 'input': { 'name': 'time' } }, "
                                         "{ 'on': 'key:ctrl+shift+y', 'call': 'layout.set', 'input': { 'name': 'none' } }]").replace('\'', '"'));
        QTRY_VERIFY(api()->shortcuts().contains("layout.set"));
        QTest::keyClick(win_, Qt::Key_B, kCtrlShift);
        QTRY_VERIFY(!theme->dark());
        QTest::keyClick(win_, Qt::Key_B, kCtrlShift);
        QTRY_VERIFY(theme->dark());
        QTest::keyClick(win_, Qt::Key_Y, kCtrlShift);
        QTRY_VERIFY(problem().contains("none"));
        win_->setProperty("problem", "");
        write("triggers.json", "[]");
    }

    // 图标和选项：立即更新，不重新加载 mod；默认的样子与没有选项时相同
    void styles() {
        installMod("badge", "\"area\": \"right\", \"options\": { \"size\": { \"type\": \"int\", \"default\": 20 }, \"picture\": { \"type\": \"path\", \"default\": \"\" } }",
                   "Panel { id: root; property int loads: 0; Component.onCompleted: ++loads\n"
                   "Rectangle { objectName: \"badge\"; width: root.options.size; height: 20; color: \"red\"; property int loads: root.loads; property bool started: false\n"
                   "Component.onCompleted: started = width === root.options.size\n"
                   "Image { objectName: \"badgePicture\"; source: root.options.picture; width: 20; height: 20 } } }");
        QTRY_VERIFY(api()->catalog()->mod("badge"));
        api()->open("badge");
        QTRY_VERIFY(shown("badge") && shown("button-badge"));
        QPointer<QQuickItem> badge = item("badge");
        QCOMPARE(badge->width(), 20);
        QVERIFY(badge->property("started").toBool());
        QTest::mouseMove(win_, {600, 400});
        const QString row = "row-" + current();
        QTRY_COMPARE(item("barTitle")->x(), 12);
        const double before = item(row)->height(), bar = item("panelBar")->height();
        QCOMPARE(bar, 28);
        QVERIFY(shown("location"));
        QCOMPARE(item("button-badge")->size(), QSizeF(30, 26));
        const QColor accent("#ff00aa");
        const auto pink = [&](const QString& name) {  // 这个元素中有没有用到新的颜色
            const QImage image = screenshot();
            const QRect r = rectOf(name).toRect().intersected(image.rect());
            for (int y = r.top(); y <= r.bottom(); ++y)
                for (int x = r.left(); x <= r.right(); ++x)
                    if (image.pixelColor(x, y) == accent) return true;
            return false;
        };
        QVERIFY(!pink("button-badge"));

        write("styles/main/badge/pink.svg", "<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16'><rect width='16' height='16' fill='#ff00aa'/></svg>");
        write("styles/main/badge/style.json", "{ \"icon\": \"pink.svg\", \"options\": { \"size\": 60, \"picture\": \"pink.svg\" } }");
        QTRY_COMPARE(badge ? badge->width() : 0, 60);
        QTRY_VERIFY(pink("button-badge") && pink("badgePicture"));
        QCOMPARE(item("badge"), badge.data());
        QCOMPARE(badge->property("loads").toInt(), 1);

        write("settings.json", "{ \"styles\": { \"workspaces\": { \"options\": { \"mark\": \"bar\" }, \"parts\": { \"row\": { \"height\": 54 } } },"
                               " \"toolbar\": { \"options\": { \"location\": false, \"iconSize\": 20 } },"
                               " \"panel-bar\": { \"options\": { \"centered\": true }, \"parts\": { \"bar\": { \"height\": 40 } } } } }");
        QTRY_COMPARE(item(row)->height(), before + 20);
        QTRY_COMPARE(item("panelBar")->height(), 40);
        QTRY_VERIFY(item("barTitle")->x() > 100);
        QCOMPARE(item("mark-" + current())->x(), 0);
        QVERIFY(!shown("location"));
        QCOMPARE(item("button-badge")->size(), QSizeF(34, 30));
        QTest::qWait(200);
        shot("styles");
        QVERIFY2(problem().isEmpty(), qPrintable(problem()));

        // 图片换了内容，名称不变
        write("styles/main/badge/pink.svg", "<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16'><rect width='16' height='16' fill='#00ff00'/></svg>");
        QTRY_VERIFY(!pink("button-badge") && !pink("badgePicture"));

        QVERIFY(QDir(config() + "/styles/main/badge").removeRecursively());
        write("settings.json", "{}");
        QTRY_COMPARE(badge ? badge->width() : 0, 20);
        QTRY_COMPARE(item(row)->height(), before);
        QTRY_COMPARE(item("panelBar")->height(), bar);
        QMetaObject::invokeMethod(badge->parentItem(), "close");
        QTRY_VERIFY(!item("badge"));
        QVERIFY(QDir(config() + "/mods/badge").removeRecursively());
        QTRY_VERIFY(!api()->catalog()->mod("badge"));
    }

    // 部件：公用控件的样式用于所有 mod，某个 mod 的只用于它；没有写时与原来相同
    void parts() {
        const auto style = [&](const QString& styles) {
            const QVariantMap before = catalog()->part("mod-menu", "item"), others = catalog()->part("", "item");
            write("settings.json", QString("{ 'styles': {" + styles + "} }").replace('\'', '"'));
            QTRY_VERIFY(catalog()->part("mod-menu", "item") != before || catalog()->part("", "item") != others);
            QTest::qWait(100);
        };
        const auto pixel = [&](const QRectF& r, qreal x, qreal y) { return screenshot().pixelColor((r.topLeft() + QPointF(x, y)).toPoint()); };
        const auto openMenu = [&] {
            QTest::keyClick(win_, Qt::Key_P, kCtrlShift);
            QTRY_VERIFY(shown("modFilter") && shown("mod-review") && item("modFilter")->hasActiveFocus());
            QTest::mouseMove(win_, {5, 5});
            QTest::qWait(100);
        };
        const auto box = [&] { return item("modFilter")->parentItem()->parentItem(); };
        const auto boxRect = [&] { return box()->mapRectToScene(box()->boundingRect()); };
        const Theme* theme = api()->theme();
        openMenu();
        shot("parts-plain");
        QString first, second;  // 选中的（总是第一项）和它下面的
        for (QQuickItem* row : item("mod-review")->parentItem()->childItems())
            if (row->objectName().startsWith("mod-") && row->y() < 40) (row->property("selected").toBool() ? first : second) = row->objectName();
        QVERIFY2(!first.isEmpty() && !second.isEmpty(), qPrintable(first + ' ' + second));
        QCOMPARE(rectOf(first).height(), 34);
        QCOMPARE(pixel(rectOf(first), 200, 17), theme->accentBackground());
        QCOMPARE(pixel(rectOf(second), 200, 17), theme->popup());
        QCOMPARE(pixel(boxRect(), 100, 0), theme->border());
        QCOMPARE(pixel(rectOf("modFilter"), 300, 5), theme->input());

        // 样式变化的同时收回列表中的一项：它已经脱离 engine，稍后才真正删除
        std::unique_ptr<QObject> list;
        bool left = false;
        const auto leaving = connect(catalog(), &Catalog::changed, this, [&] {
            for (QQuickItem* row : qobject_cast<QQuickItem*>(list.get())->childItems())
                if (row->property("look").isValid()) {
                    list->setProperty("count", 0);
                    left = !qmlEngine(row);
                }
        });
        QQmlComponent file(engine_.get());
        file.setData("import QtQuick\nimport Cerdr\nItem { property int count: 1; Repeater { model: parent.count; delegate: Part { name: 'button' } } }", QUrl());
        list.reset(file.create());
        QVERIFY2(list, qPrintable(file.errorString()));

        style("'controls': { 'parts': { 'button': { 'fill': '#102030', 'fillTo': '#304050' }, "
              "'item': { 'fill': '#102030', 'height': 44, 'spacing': 6, 'text': '#ffee00', 'selected': { 'fill': '#ff00aa' } }, "
              "'popup': { 'fill': '#203040', 'border': '#00ff88', 'borderWidth': 3, 'radius': 0 }, "
              "'input': { 'fill': '#302010', 'sides': ['bottom'], 'border': '#00ff88', 'borderWidth': 2 } } }");
        QVERIFY(left);
        disconnect(leaving);
        QCOMPARE(rectOf(first).height(), 44);
        QCOMPARE(rectOf(second).y() - rectOf(first).y(), 50);
        QVERIFY(item(first)->property("selected").toBool());
        QCOMPARE(pixel(rectOf(first), 200, 22), QColor("#ff00aa"));
        QCOMPARE(pixel(rectOf(second), 200, 22), QColor("#102030"));
        QCOMPARE(pixel(boxRect(), 100, 2), QColor("#00ff88"));
        QCOMPARE(pixel(boxRect(), 0, 0), QColor("#00ff88"));  // 没有圆角
        QCOMPARE(pixel(boxRect(), 100, 4), QColor("#203040"));
        QCOMPARE(pixel(rectOf("modFilter"), 300, 5), QColor("#302010"));
        QCOMPARE(pixel(rectOf("modFilter"), 300, rectOf("modFilter").height() - 1), QColor("#00ff88"));  // 只画下边
        QCOMPARE(pixel(rectOf("modFilter"), 0, 5), QColor("#302010"));
        const QImage screen = screenshot();
        bool yellow = false;  // 图标与这一行的文字同色
        for (int y = 14; y < 30; ++y)
            for (int x = 10; x < 26; ++x) {
                const QColor c = screen.pixelColor((rectOf(first).topLeft() + QPointF(x, y)).toPoint());
                yellow = yellow || (c.green() > 180 && c.blue() < 80);
            }
        QVERIFY(yellow);
        // 没有写鼠标经过的样子时，比底色亮一点
        QTest::mouseMove(win_, rectOf(second).center().toPoint());
        QTRY_VERIFY(pixel(rectOf(second), 200, 22).lightness() > QColor("#102030").lightness());
        QVERIFY(pixel(rectOf(second), 200, 22) != theme->hover());
        shot("parts");

        // 只用于一个 mod 的
        QImage frame(12, 12, QImage::Format_ARGB32);
        frame.fill(QColor("#ff8800"));
        for (int y = 4; y < 8; ++y)
            for (int x = 4; x < 8; ++x) frame.setPixelColor(x, y, Qt::transparent);
        QVERIFY(frame.save(config() + "/frame.png"));
        style("'controls': { 'parts': { 'item': { 'fill': '#102030' }, 'popup': { 'shadow': '#00000080', 'shadowSize': 8, 'shadowOffset': 4 } } }, "
              "'mod-menu': { 'parts': { 'item': { 'image': 'frame.png', 'edges': 4, 'height': 40 }, 'input': { 'fill': '#445566', 'fillTo': '#665544', 'across': true } } }");
        QTest::mouseMove(win_, {5, 5});
        QTRY_COMPARE(pixel(rectOf(second), 200, 2), QColor("#ff8800"));
        QCOMPARE(pixel(rectOf(second), 200, 20), QColor("#102030"));  // 图片画在底色上面，底色来自公用控件的
        QCOMPARE(pixel(rectOf(second), 2, 20), QColor("#ff8800"));
        QCOMPARE(pixel(rectOf(second), 6, 20), QColor("#102030"));  // 中间的部分拉长时，边框的颜色没有混进来
        QVERIFY(pixel(rectOf("modFilter"), 2, 5).blue() > pixel(rectOf("modFilter"), 2, 5).red());
        QVERIFY(pixel(rectOf("modFilter"), rectOf("modFilter").width() - 3, 5).blue() < pixel(rectOf("modFilter"), rectOf("modFilter").width() - 3, 5).red());
        shot("parts-image");
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("modFilter"));
        write("layouts/below.json", "{ \"title\": \"下方\", \"workspace\": { \"column\": [{ \"function\": \"terminal.open\", \"open\": true }, { \"other\": true, \"size\": 300 }] } }");
        openList();
        QTRY_VERIFY(shown("layoutRow-below"));
        QTest::mouseMove(win_, {5, 5});
        QTest::qWait(50);
        for (const int y : {2, 17}) QCOMPARE(pixel(rectOf("layoutRow-below"), 200, y), QColor("#102030"));  // 不是菜单，只用公用控件的，没有图片
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("layoutList"));

        // 窗口认识的名称与后台检查的一致
        style("'controls': { 'parts': { 'item': { 'nothing': 1, 'radius': 9 } } }");
        const auto known = [&] {
            for (const QString& p : catalog()->problems())
                if (p.contains("不认识 nothing")) return p.section("可以使用：", 1).split("、");
            return QStringList();
        };
        QTRY_VERIFY(!known().isEmpty());
        QStringList mine, given = known();
        const QMetaObject& look = Look::staticMetaObject;
        for (int i = look.propertyOffset(); i < look.propertyCount(); ++i)
            if (const QString name = look.property(i).name(); !QStringList{"part", "hovered", "selected", "mark", "family", "boldness", "gaps", "larger"}.contains(name)) mine << name;
        mine.sort();
        given.sort();
        QCOMPARE(mine, given);
        write("settings.json", "{}");
        QTRY_VERIFY(catalog()->problems().isEmpty());
        openMenu();
        QCOMPARE(rectOf("mod-review").height(), 34);
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("modFilter"));
    }

    // 自带的 mod 各自的部件，以及横条、图标按钮和标签页
    void modParts() {
        const auto pixel = [&](const QString& name, qreal x, qreal y) {
            const QRectF r = rectOf(name);
            return screenshot().pixelColor((r.topLeft() + QPointF(x < 0 ? r.width() + x : x, y < 0 ? r.height() + y : y)).toPoint());
        };
        write("../parted/a.txt", "one\n");
        write("../parted/b.txt", "two\n");
        const QString folder = repo("parted");
        write("../parted/a.txt", "one\nmore\n");
        write("../parted/b.txt", "changed\n");
        const QString first = "row-" + current();
        QTest::keyClick(win_, Qt::Key_T, kCtrlShift);
        QTRY_VERIFY("row-" + current() != first && findView());
        const QString row = "row-" + current();
        api()->call("diff.view", {{"repo", folder}});
        QTRY_VERIFY(items("fileName").size() == 2 && shown("files"));
        QTest::mouseMove(win_, {600, 600});
        QTest::qWait(150);
        const qreal before = item(row)->height();
        write("settings.json", QString("{ 'styles': {"
              "'controls': { 'parts': {"
              "  'bar': { 'fill': '#203040', 'text': '#ffee00', 'selected': { 'fill': '#000080' } },"
              "  'iconButton': { 'selected': { 'fill': '#ff00aa' } },"
              "  'item': { 'fill': '#102030', 'selected': { 'fill': '#884400' } } } },"
              "'workspaces': { 'parts': { 'row': { 'height': 50, 'spacing': 4, 'selected': { 'fill': '#006600' } }, 'group': { 'fill': '#334455', 'height': 40 } } },"
              "'panel-bar': { 'parts': { 'bar': { 'height': 40 } } },"
              "'review': { 'options': { 'files': 'top' }, 'parts': { 'file': { 'height': 40 }, 'fileRow': { 'fill': '#665544', 'height': 50 }, 'fileList': { 'fill': '#445500' } } } } }")
              .replace('\'', '"'));
        QTRY_COMPARE(item(row)->height(), before + 16);
        QTRY_COMPARE(item("fileName")->parentItem()->height(), 50);
        QTest::qWait(200);
        shot("mod-parts");
        // 只写了公用控件的，全部一起变；mod 自己的先于它们
        QCOMPARE(pixel("location", 2, -30), QColor("#203040"));  // 工具栏
        QCOMPARE(pixel(row, -3, 3), QColor("#006600"));
        QCOMPARE(pixel(first, -3, 3), QColor("#102030"));
        QCOMPARE(std::abs(rectOf(row).y() - rectOf(first).y()), item(first)->height() + 4);
        QCOMPARE(pixel("group", -2, 2), QColor("#334455"));
        QCOMPARE(pixel("button-review", 3, 5), QColor("#ff00aa"));
        QList<QQuickItem*> bars = items("panelBar");
        QCOMPARE(bars.size(), 2);
        int active = 0;
        for (QQuickItem* bar : bars) {
            QCOMPARE(bar->height(), 40);
            const QColor c = screenshot().pixelColor(bar->mapToScene({bar->width() / 2, 5}).toPoint());
            QVERIFY(c == QColor("#000080") || c == QColor("#203040"));
            active += c == QColor("#000080");
        }
        QCOMPARE(active, 1);
        QCOMPARE(items("file")[0]->height(), 40);
        QCOMPARE(items("file")[0]->property("color").value<QColor>(), QColor("#884400"));
        QCOMPARE(items("file")[1]->property("color").value<QColor>(), QColor("#102030"));
        QVERIFY(rectOf("files").y() < rectOf("changes").y() && rectOf("files").x() == rectOf("changes").x());
        QCOMPARE(pixel("fileName", -2, -30), QColor("#665544"));
        // 按钮和列表照常能点
        clickBar("review", "closePanel");
        QTRY_COMPARE(workspaces_->current()->panels()->count(), 1);
        click(first);
        QTRY_COMPARE("row-" + current(), first);
        write("settings.json", "{}");
        QTRY_COMPARE(item(row)->height(), before);
        QVERIFY2(problem().isEmpty(), qPrintable(problem()));
        workspaces_->closeNow(workspace(row.mid(4)));
        QTRY_VERIFY(!item(row));
    }

    // 请 AI 生成样式：用假的 claude 代替，它给说明中列出的每个 mod 画一个图标
    void makeStyles() {
        // 与真的一样报告状态，做完以后等下一句话，空行时退出
        write("../silent/claude", "#!/bin/sh\n"
              "say() { printf '\\033]7501;state=%s:app=claude-code\\007' \"$1\"; }\n"
              "line=$1\n"
              "while [ -n \"$line\" ]; do\n"
              "  say working\n"
              "  job=$(printf '%s' \"$line\" | grep -o '\\.jobs/[0-9-]*\\.json')\n"
              "  case $line in *问用户想怎样改*) echo \"asked\";; *slow*) say blocked; echo \"waiting\";; *)\n"
              "    grep -o '\"folder\": \"[^\"]*\"' \"$job\" | cut -d'\"' -f4 | while read f; do\n"
              "      mkdir -p \"$f\"\n"
              "      echo \"<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16'><rect width='16' height='16' fill='#ff00aa'/></svg>\" > \"$f/icon.svg\"\n"
              "      case $f in\n"
              "        */controls) echo '{ \"parts\": { \"button\": { \"fill\": \"#ff00aa\" } } }' > \"$f/style.json\";;\n"
              "        *) echo '{ \"icon\": \"icon.svg\" }' > \"$f/style.json\";;\n"
              "      esac\n"
              "    done\n"
              "    cerdr styles; times=$((times + 1)); echo \"made $2 $3\"; echo \"times:$times\";;\n"
              "  esac\n"
              "  case $line in *slow*) ;; *) say idle;; esac\n"
              "  read -r line || exit\n"
              "done\n");
        QVERIFY(QFile::setPermissions(dir_.path() + "/silent/claude", QFile::ReadOwner | QFile::ExeOwner));
        const auto pink = [&](const QString& name) {
            const QImage image = screenshot();
            const QRect r = rectOf(name).toRect().intersected(image.rect());
            for (int y = r.top(); y <= r.bottom(); ++y)
                for (int x = r.left(); x <= r.right(); ++x)
                    if (image.pixelColor(x, y) == QColor("#ff00aa")) return true;
            return false;
        };
        // 工作区里有几个终端，取得到键盘焦点的
        const auto focused = [&] { return (view_ = qobject_cast<TerminalView*>(win_->activeFocusItem())) != nullptr; };
        const auto terminals = [&] { return workspaces_->current()->terminals().size(); };
        const auto open = [&](const QString& mod) {
            api()->call("style.adjust");
            QTRY_VERIFY(shown("styleRow-" + mod));
            QTest::qWait(50);
            click("styleRow-" + mod);
            QTRY_VERIFY(item("styleRow-" + mod)->height() > 40);
            QTest::qWait(50);
        };

        // 没有安装 Claude Code 时不能生成
        api()->call("style.adjust");
        QTRY_VERIFY(shown("styleList") && shown("styleRow-review") && shown("styleRow-workspaces"));
        QVERIFY(!item("styleRow-layouts") && !item("styleRow-styles"));
        QVERIFY(shown("styleRow-controls") && item("styleRow-controls")->y() == 0);  // 公用控件在最前面
        QCOMPARE(textOf("styleFrom-controls"), QString("原样"));
        QTRY_VERIFY(textOf("styleNote").contains("没有找到 Claude Code"));
        QVERIFY(!shown("styleAll"));
        QCOMPARE(textOf("styleFrom-review"), QString("原样"));
        QTRY_VERIFY(item("styleKeys")->hasActiveFocus());
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("styleList"));

        QVERIFY(QDir().mkpath(dir_.path() + "/claude"));
        // 装好以后会问用户两件事，事先回答，否则对话框会换掉后面打开的列表
        int answered = 0;
        api()->link()->request("guide.answer", {{"choice", "never"}}, [&](const QJsonObject&, const QString& e) { answered += e.isEmpty(); });
        api()->link()->request("confirm.set", {{"on", false}}, [&](const QJsonObject&, const QString& e) { answered += e.isEmpty(); });
        QTRY_COMPARE(answered, 2);
        api()->confirm()->load();
        QTRY_VERIFY(api()->confirm()->available());
        QVERIFY(!api()->confirm()->wanted() && !api()->guide()->wanted());
        const auto before = terminals();
        open("review");
        QVERIFY(shown("styleAll") && shown("styleGenerate") && !shown("styleReset") && !shown("styleAdjust"));
        shot("style-list");
        QVERIFY(!pink("button-review"));
        click("styleGenerate");
        QTRY_VERIFY(!item("styleList"));
        QTRY_COMPARE(terminals(), before + 1);
        QTRY_VERIFY(pink("button-review"));
        QTRY_VERIFY(focused() && shows("made"));
        QTRY_VERIFY2(shows("made --permission-mode acceptEdits"), qPrintable(state()));
        QVERIFY2(shows("没有问题"), qPrintable(state()));
        QTest::qWait(100);
        shot("style-made");
        TerminalView* made = view_;

        // 公用控件：全部按钮一起变，恢复原样后变回来
        open("controls");
        QVERIFY(!pink("styleGenerate"));
        click("styleGenerate");
        QTRY_VERIFY(!item("styleList"));
        QTRY_COMPARE(catalog()->part("", "button")["fill"].value<QColor>(), QColor("#ff00aa"));
        QTRY_VERIFY(focused() && view_ == made && !workspaces_->current()->terminals().isEmpty());
        open("controls");
        QVERIFY(pink("styleGenerate") && pink("styleAll"));
        shot("style-controls");
        click("styleReset");
        QTRY_COMPARE(textOf("styleFrom-controls"), QString("原样"));
        QTRY_VERIFY(!pink("styleGenerate"));
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("styleList"));

        // 终端还在时转到它，不打开新的
        open("review");
        QCOMPARE(textOf("styleFrom-review"), QString("你选用的"));
        QVERIFY(shown("styleReset"));
        click("styleAdjust");
        QTRY_VERIFY(!item("styleList"));
        QTRY_VERIFY(focused() && view_ == made);
        QCOMPARE(terminals(), before + 1);
        // 空闲时把下一个交给它，不打开新的；它做过的都能转到它
        const auto times = [](const TerminalView* v) {  // 做过几次。前面的可能已经不在屏幕上，因此由它自己数
            const QString text = v->plainText();
            const qsizetype at = text.lastIndexOf("times:");
            return at < 0 ? 0 : text.mid(at + 6, 1).toInt();
        };
        const auto talks = [&] { return times(view_); };
        QCOMPARE(talks(), 2);
        open("terminal");
        click("styleGenerate");
        QTRY_VERIFY(!item("styleList"));
        QTRY_VERIFY(pink("button-terminal"));
        QTRY_VERIFY(focused() && view_ == made);
        QTRY_COMPARE(talks(), 3);
        QCOMPARE(terminals(), before + 1);
        open("terminal");
        click("styleAdjust");
        QTRY_VERIFY(!item("styleList"));
        QTRY_VERIFY(focused() && view_ == made);
        QCOMPARE(talks(), 3);
        // 它在等用户同意时不能替用户按回车，打开新的
        type("slow");
        QTRY_VERIFY2(shows("waiting"), qPrintable(state()));
        open("agents");
        click("styleGenerate");
        QTRY_COMPARE(terminals(), before + 2);
        QTRY_VERIFY(focused() && view_ != made && shows("made"));
        QVERIFY(!made->plainText().contains("asked") && times(made) == 3);
        QTest::qWait(400);  // 按回车是稍后进行的
        QCOMPARE(times(made), 3);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_COMPARE(terminals(), before + 1);
        QTRY_VERIFY(focused() && view_ == made);
        // 关闭以后打开新的，从现在的改起
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_COMPARE(terminals(), before);
        open("review");
        click("styleAdjust");
        QTRY_COMPARE(terminals(), before + 1);
        QTRY_VERIFY(focused() && shows("asked"));
        QVERIFY(pink("button-review"));
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_COMPARE(terminals(), before);

        // 恢复原样，再换回来
        open("review");
        click("styleReset");
        QTRY_COMPARE(textOf("styleFrom-review"), QString("原样"));
        QTRY_VERIFY(!pink("button-review"));
        QTRY_VERIFY(shown("styleEarlier-0"));
        QTest::qWait(100);
        QVERIFY(pink("styleEarlier-0"));
        shot("style-earlier");
        click("styleEarlier-0");
        QTRY_COMPARE(textOf("styleFrom-review"), QString("你选用的"));
        QTRY_VERIFY(pink("button-review") && !item("styleEarlier-0"));

        // 写在设置中的不能在这里调整，也不为它生成
        write("settings.json", "{ \"styles\": { \"terminal\": { \"icon\": \"mods/none.svg\" }, \"workspaces\": { \"options\": { \"mark\": \"bar\" } } } }");
        QTRY_COMPARE(textOf("styleFrom-workspaces"), QString("写在 settings.json"));
        click("styleRow-workspaces");
        QTRY_VERIFY(!shown("styleGenerate"));
        write("settings.json", "{ \"styles\": { \"workspaces\": { \"options\": { \"mark\": \"bar\" } } } }");
        QTRY_COMPARE(textOf("styleFrom-terminal"), QString("你选用的"));
        win_->setProperty("problem", "");
        click("styleAll");
        QTRY_VERIFY(!item("styleList"));
        QTRY_VERIFY(pink("button-terminal"));
        QTRY_VERIFY(QFile::exists(config() + "/styles/main/toolbar/style.json"));
        QVERIFY(!QFile::exists(config() + "/styles/main/workspaces"));
        QTRY_VERIFY(focused() && shows("made"));
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_COMPARE(terminals(), before);

        QTRY_VERIFY(findView());
        QVERIFY(QDir(config() + "/styles").removeRecursively());
        QVERIFY(QDir().mkpath(config() + "/styles"));
        write("settings.json", "{}");
        QTRY_VERIFY(!pink("button-terminal"));
        QVERIFY(QDir(dir_.path() + "/claude").removeRecursively());
        api()->confirm()->load();
        QTRY_VERIFY(!api()->confirm()->available());
        QVERIFY(QFile::remove(dir_.path() + "/silent/claude"));
        QVERIFY2(problem().isEmpty(), qPrintable(problem()));
    }

    // 示例 layout 的效果跟着它来，跟着它走，不需要安装
    void effects() {
        copyTree(CERDR_EXAMPLES "/layouts/night", "layouts/night");
        QTRY_VERIFY(!about("night").isEmpty());
        openList();
        QVERIFY(!shown("about-night"));
        click("layoutRow-night");
        QTRY_COMPARE(layout(), QString("night"));
        QTRY_COMPARE(api()->catalog()->effects(), QStringList{"night/Glow.qml"});
        QTRY_VERIFY(shown("glow"));
        QTRY_VERIFY(rectOf("terminal").left() < 20);  // 列表换到了右边
        QTest::qWait(200);
        QVERIFY(!shown("missing"));
        for (const QVariant& m : api()->mods()) QVERIFY(!m.toMap()["id"].toString().contains("Glow"));
        shot("night");
        // 它的参数
        const auto set = [&](const char* name, const QVariant& value) { api()->call("layout.set", {{"name", name}, {"value", value}}); };
        QCOMPARE(item("glow")->property("speed").toInt(), 16);
        QPointer<QQuickItem> glow = item("glow");
        set("speed", 30);
        QTRY_COMPARE(item("glow")->property("speed").toInt(), 30);
        QCOMPARE(item("glow"), glow.data());
        set("side", "左边");
        QTRY_VERIFY(rectOf("terminal").left() > 200);
        set("glow", false);
        QTRY_VERIFY(!item("glow"));
        use("main");
        QTRY_VERIFY(!item("glow"));
        QVERIFY2(problem().isEmpty(), qPrintable(problem()));
    }

    // 缺少的 mod 不能直接安装：询问一次，不装也能用
    void missing() {
        write("layouts/lack.json", "{ \"title\": \"缺少\", \"toolbar\": [{ \"mod\": \"lost\" }] }");
        use("lack");
        waitMissing();
        QVERIFY2(missingText().contains("“缺少”") && missingText().contains("lost") && missingText().contains("工具栏上少一个按钮") && missingText().contains("自己安装"),
                 qPrintable(missingText()));
        QVERIFY(!item("missing-install") && !shown("missingCheck"));  // 没有写从哪里取得
        QTest::qWait(50);
        shot("missing-unknown");
        // 键盘归对话框，不会送进终端；其它快捷键不起作用
        QTRY_VERIFY(!view_->hasActiveFocus());
        QTest::keyClick(win_, Qt::Key_L, kCtrlShift);
        QTest::keyClick(win_, 'x');
        QVERIFY(!item("layoutList") && shown("missing"));
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(!shown("missing"));
        QTRY_VERIFY(findView());
        QVERIFY(!shows("x"));
        QTRY_VERIFY(!api()->catalog()->asks());
        use("main");
        use("lack");
        QTest::qWait(300);
        QVERIFY(!shown("missing"));  // 只问一次
        installMod("lost", "\"area\": \"right\"", "Panel {}");
        QTRY_VERIFY(about("lack")["missing"].toList().isEmpty());
        QVERIFY(QDir(config() + "/mods/lost").removeRecursively());
    }

    // 有几个时由用户选择安装哪几个
    void choosing() {
        QString mods;
        for (const char* id : {"first", "second", "third"}) {
            write(QStringLiteral("../%1/mod.json").arg(id), QStringLiteral("{ \"id\": \"%1\", \"title\": \"%1\", \"main\": \"Main.qml\" }").arg(id));
            write(QStringLiteral("../%1/Main.qml").arg(id), "import Cerdr\nPanel {}\n");
            mods += QStringLiteral("%1\"%2\": \"%3\"").arg(mods.isEmpty() ? "" : ", ", id, repo(id));
        }
        write("layouts/three.json", "{ \"title\": \"三个\", \"mods\": { " + mods + " },"
              "\"window\": { \"row\": [{ \"function\": \"workspace.list\", \"mod\": \"first\", \"size\": 200 }, { \"content\": true }] },"
              "\"workspace\": { \"row\": [{ \"function\": \"terminal.open\", \"open\": true }, { \"mod\": \"unknown\" }, { \"other\": true }] } }");
        const auto checked = [&](const QString& id) {
            return items("missingCheck", item("missingRow-" + id)).value(0)->property("checked").toBool();
        };
        const auto button = [&] { return item("missing-install")->property("text").toString(); };
        use("three");
        waitMissing();
        QVERIFY(shown("missingRow-unknown"));
        QVERIFY(checked("first") && checked("second") && checked("third") && !checked("unknown"));
        QCOMPARE(button(), QString("安装选中的 3 个"));
        QVERIFY2(missingText().contains("它的位置由“工作区列表”代替") && missingText().contains("不装也不影响摆放") && missingText().contains("工作区里没有它"),
                 qPrintable(missingText()));
        shot("missing-choose");
        click("missingRow-second");
        QVERIFY(!checked("second"));
        click("missingRow-unknown");  // 不能选
        QVERIFY(!checked("unknown"));
        QCOMPARE(button(), QString("安装选中的 2 个"));
        // 一个也没有选中时不能按
        for (const char* id : {"first", "third"}) click(QString("missingRow-") + id);
        QCOMPARE(button(), QString("安装选中的 0 个"));
        click("missing-install");
        QTest::qWait(100);
        QVERIFY(shown("missing") && !item("missing-install")->property("chosen").toBool());
        // 键盘：走到 third 勾上，路过的再去掉
        for (int i = 0; i < 4 && !checked("third"); ++i) {
            QTest::keyClick(win_, Qt::Key_Down);
            QTest::keyClick(win_, Qt::Key_Space);
            if (checked("first")) QTest::keyClick(win_, Qt::Key_Space);
            if (checked("second")) QTest::keyClick(win_, Qt::Key_Space);
        }
        QVERIFY(checked("third") && !checked("first") && !checked("second"));
        QTest::keyClick(win_, Qt::Key_Tab);
        QVERIFY(item("missing-install")->property("chosen").toBool());
        shot("missing-chosen");
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(api()->catalog()->mod("third"));
        QTRY_VERIFY(!shown("missing"));  // 选中的都装好了，其余的不再问
        QTRY_VERIFY(!api()->catalog()->asks());
        QVERIFY(!QFile::exists(config() + "/mods/first") && !QFile::exists(config() + "/mods/second"));
        QCOMPARE(about("three")["missing"].toList().size(), 3);
        QTest::qWait(200);
        QVERIFY(!shown("missing"));
        QVERIFY2(problem().isEmpty(), qPrintable(problem()));
        QVERIFY(QDir(config() + "/mods/third").removeRecursively());
    }

    void installing() {
        copyTree(CERDR_EXAMPLES "/mods/compact-list", "../good");
        const QString good = repo("good");
        const auto quoted = [](const QString& t) { return '"' + t + '"'; };
        const QString content =
              "{ \"title\": \"全部\", \"window\": { \"row\": [{ \"mod\": \"compact-list\", \"size\": 200 }, { \"content\": true }] },"
              "\"toolbar\": [{ \"mod\": \"gone\" }],"
              "\"mods\": { \"compact-list\": " + quoted("file://" + good) + ", \"gone\": " + quoted(dir_.path() + "/gone") + " } }";
        write("layouts/full.json", content);
        write("layouts/other.json", content);
        QTRY_VERIFY(!about("full").isEmpty());
        use("full");
        waitMissing();
        QVERIFY(item("missing-install"));
        QVERIFY2(missingText().contains("file://" + good) && missingText().contains("compact-list") && missingText().contains("它在窗口上的位置空着"), qPrintable(missingText()));
        QTest::qWait(50);
        shot("missing");
        QTest::keyClick(win_, Qt::Key_Return);  // 默认是先不安装
        QTRY_VERIFY(!shown("missing"));
        QTest::qWait(200);
        QVERIFY(!QFile::exists(config() + "/mods/compact-list"));
        QVERIFY(std::ranges::any_of(allItems(win_->contentItem()), [](const QQuickItem* i) {  // 它的位置上
            return i->isVisible() && i->property("text").toString() == "没有安装 compact-list";
        }));

        openList();
        shot("layouts-missing");
        QVERIFY(shown("install-full") && shown("install-other"));
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("layoutList"));

        // 第一次询问时就安装：一个装好，另一个的原因留着
        use("other");
        waitMissing();
        QTest::keyClick(win_, Qt::Key_Tab);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(missingText().contains("不能取得"));
        QTRY_VERIFY(!missingText().contains("compact-list"));  // 装好的不再列出
        QTRY_VERIFY(api()->catalog()->mod("compact-list"));
        QTest::qWait(200);
        QVERIFY2(missingText().contains("不能取得"), qPrintable(missingText()));
        shot("missing-failed");
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!shown("missing"));
        QTRY_VERIFY(!api()->catalog()->asks());

        // 以后在列表中安装
        openList();
        click("install-other");
        waitMissing();
        QTRY_VERIFY(!item("layoutList"));
        QTest::qWait(50);
        click("missing-install");
        QTRY_VERIFY(missingText().contains("不能取得"));

        // 再试一次，成功以后自动关闭
        write("../gone/mod.json", "{ \"id\": \"gone\", \"title\": \"gone\", \"main\": \"Main.qml\" }");
        write("../gone/Main.qml", "import Cerdr\nPanel {}\n");
        repo("gone");
        QTest::keyClick(win_, Qt::Key_Tab);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(api()->catalog()->mod("gone"));
        QTRY_VERIFY(!shown("missing"));
        QTRY_VERIFY(findView());
        QVERIFY2(problem().isEmpty(), qPrintable(problem()));
        QTest::qWait(100);
        shot("installed");
    }

    // 标题前面的图标由 mod 决定，没有时不占位置；agent 的头像由 layout 给出
    void titleIcons() {
        const QStringList colors{"#ff00aa", "#00ff00", "#00aaff"};
        const auto picture = [](const QString& color) {
            return "<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16'><rect width='16' height='16' fill='" + color + "'/></svg>";
        };
        const auto colorOf = [&](QQuickItem* i) { return screenshot().pixelColor(i->mapToScene(i->boundingRect().center()).toPoint()).name(); };
        write("mods/flag/flag.svg", picture(colors[0]));
        installMod("flag", "\"area\": \"right\"", "Panel { objectName: \"flag\"; property bool on: true; icon: on ? \"flag.svg\" : \"\" }");
        QString faces;
        for (const QString& c : colors) {
            write("layouts/faces/" + c.mid(1) + ".svg", picture(c));
            faces += (faces.isEmpty() ? "\"" : ", \"") + c.mid(1) + ".svg\"";
        }
        const auto layoutWith = [&](const QString& icons) {
            write("layouts/faces/layout.json", "{ \"title\": \"头像\", \"workspace\": { \"row\": [{ \"function\": \"terminal.open\", \"open\": true, \"together\": \"tabs\" },"
                  " { \"other\": true }] }, \"styles\": { \"terminal\": { \"options\": { \"agentIcons\": [" + icons + "] } } } }");
        };
        layoutWith(faces);
        use("faces");
        run("cat");
        QTRY_VERIFY(api()->catalog()->mod("flag"));
        api()->open("flag");
        QTRY_VERIFY(shown("flag") && inBar("flag", "barIcon") && inBar("terminal", "barIcon"));
        QQuickItem* const icon = inBar("flag", "barIcon");
        QQuickItem* const title = inBar("flag", "barTitle");
        QTRY_COMPARE(colorOf(icon), colors[0]);  // 相对的路径从 mod 的目录算起，不是标题栏的
        QCOMPARE(icon->size(), QSizeF(18, 18));
        QCOMPARE(title->x(), icon->x() + icon->width() + 8);
        QVERIFY(!inBar("terminal", "barIcon")->isVisible());  // 不是 agent
        QCOMPARE(inBar("terminal", "barTitle")->x(), 12);
        item("flag")->setProperty("on", false);
        QTRY_VERIFY(!icon->isVisible());
        QCOMPARE(title->x(), 12);
        QMetaObject::invokeMethod(item("flag"), "close");  // 让标签页都放得下，放不下时会滚动
        QTRY_VERIFY(!item("flag"));

        // 两个 agent 排成标签页，各是固定的一张
        for (int i = 0; i < 2; ++i) api()->call("terminal.open", {{"command", report("state=idle:app=demo") + "cat"}});
        const auto visible = [&](const QString& name) {
            QList<QQuickItem*> all = items(name);
            all.removeIf([](const QQuickItem* i) { return !i->isVisible(); });
            return all;
        };
        QTRY_COMPARE(visible("tabTitle").size(), 3);
        QTRY_COMPARE(visible("tabIcon").size(), 2);
        QTest::qWait(100);
        const auto right = [&](const QStringList& from) {
            for (QQuickItem* face : visible("tabIcon")) {
                const auto* panel = face->parentItem()->property("modelData").value<PanelInfo*>();
                if (!panel || colorOf(face) != from[panel->id().mid(1).toInt() % from.size()]) return false;
            }
            return true;
        };
        QTRY_VERIFY(right(colors));
        shot("title-icons");
        layoutWith("\"" + colors[2].mid(1) + ".svg\"");
        QTRY_VERIFY(right({colors[2]}));
        layoutWith("");
        QTRY_VERIFY(visible("tabIcon").isEmpty());
        for (const QQuickItem* t : visible("tabTitle")) QCOMPARE(t->x(), t->parentItem()->findChild<QQuickItem*>("tabMark")->isVisible() ? 21 : 8);
        QVERIFY2(problem().isEmpty(), qPrintable(problem()));
    }
};

CERDR_TEST_MAIN(LayoutsTest)
#include "layouts_test.moc"
