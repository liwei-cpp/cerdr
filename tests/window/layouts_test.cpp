// 切换 layout：列表，已经打开的工作区跟着换，缺少的 mod 怎样安装。
#include <QProcess>

#include "window_test.h"

class LayoutsTest : public WindowTest {
    Q_OBJECT
    CerdrApi* api() const { return CerdrApi::of(engine_.get()); }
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
        QTRY_VERIFY(shown("layoutList") && shown("layoutRow-main"));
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

        // 从 mod 菜单打开
        QTest::keyClick(win_, Qt::Key_P, kCtrlShift);
        QTRY_VERIFY(shown("layout-choose"));
        QTest::qWait(50);
        shot("layouts-mod-menu");
        click("layout-choose");
        QTRY_VERIFY(shown("layoutList"));
        QTRY_VERIFY(!item("modFilter"));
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
            const QImage image = win_->grabWindow();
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

        write("settings.json", "{ \"styles\": { \"workspaces\": { \"options\": { \"rowHeight\": 54, \"mark\": \"bar\" } },"
                               " \"toolbar\": { \"options\": { \"location\": false, \"iconSize\": 20 } },"
                               " \"panel-bar\": { \"options\": { \"height\": 40, \"centered\": true } } } }");
        QTRY_COMPARE(item(row)->height(), before + 20);
        QTRY_COMPARE(item("panelBar")->height(), 40);
        QTRY_VERIFY(item("barTitle")->x() > 100);
        QCOMPARE(item("mark")->x(), 0);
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
};

CERDR_TEST_MAIN(LayoutsTest)
#include "layouts_test.moc"
