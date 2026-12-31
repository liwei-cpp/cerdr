// 英文界面：看得见的文字都已经翻译，而且放得下；没有译文的 mod 显示原文。规则见 docs/translation.md。
#include <QRegularExpression>

#include "translator.h"
#include "window_test.h"

class TranslationTest : public WindowTest {
    Q_OBJECT
    CerdrApi* api() const { return CerdrApi::of(engine_.get()); }
    bool shown(const char* name) const { return item(name) && item(name)->isVisible(); }
    bool ready(const char* name) const { return shown(name) && item(name)->hasActiveFocus(); }
    // 看得见的文字中，还是中文的，以及显示不全的
    QStringList wrong() const {
        static const QRegularExpression han("[\\x{3000}-\\x{303f}\\x{3400}-\\x{9fff}\\x{ff00}-\\x{ffef}]");
        QStringList all;
        for (QQuickItem* i : allItems(win_->contentItem())) {
            if (!i->isVisible() || i->width() <= 0) continue;
            const QString text = i->property("text").toString();
            if (text.isEmpty() || text == "中文") continue;  // 设置中每种语言用它自己的文字写
            if (text.contains("QMLTYPE") || text.contains("undefined")) all += "填错了内容：" + text;
            else if (text.contains(han)) all += "没有翻译：" + text;
            else if (i->property("truncated").toBool() && !text.contains('/')) all += "放不下：" + text;
        }
        all.removeDuplicates();
        return all;
    }
    void check(const char* name) {
        QTest::qWait(250);
        shot(qPrintable(QStringLiteral("english-") + name));
        QVERIFY2(wrong().isEmpty(), qPrintable(QString(name) + "：" + wrong().join("；")));
    }
    void reopen(const char* system) {
        engine_.reset();
        qputenv("LANGUAGE", system);
        openWindow();
    }
    QString file() const {
        QFile f(config() + "/settings.json");
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }

private slots:
    void init() {
        if (!engine_ || Translator::current()->language() != "en") reopen("en_US.UTF-8");
        if (!findView() && view_)  // 上一项把键盘留在了别的面板里
            QTest::mouseClick(win_, Qt::LeftButton, {}, view_->mapToScene({view_->width() / 2, view_->height() / 2}).toPoint());
        QTRY_VERIFY(findView());
    }

    // 语言的列表：打开以后点其中一项。每种语言一行，正在用的打勾
    QQuickItem* language(const QString& text) const {
        for (QQuickItem* row : items("menuItem"))
            for (QQuickItem* i : allItems(row))
                if (row->isVisible() && i->property("text").toString() == text) return row;
        return nullptr;
    }
    static QString checked(const QList<QQuickItem*>& rows) {
        QStringList all;
        for (QQuickItem* row : rows) {
            QString text;
            bool mark = false;
            for (QQuickItem* i : allItems(row)) {
                const QString t = i->isVisible() ? i->property("text").toString() : QString();
                if (t == "✓") mark = true;
                else if (!t.isEmpty()) text = t;
            }
            all += (mark ? "✓" : "") + text;
        }
        return all.join(" ");
    }
    void pick(const QString& text) {
        click("chooseLanguage");
        QTRY_VERIFY(language(text));
        QTest::qWait(100);
        QTest::mouseClick(win_, Qt::LeftButton, {}, language(text)->mapToScene({40, 14}).toPoint());
        QTRY_VERIFY(!language(text));
    }

    // 在设置里选择，重新打开以后生效
    void choosing() {
        reopen("zh");
        api()->call("settings.show");
        QTRY_VERIFY(ready("settings"));
        QTest::qWait(100);
        shot("settings-language");
        QCOMPARE(item("chooseLanguage")->property("text").toString(), "跟随系统  ▾");
        click("chooseLanguage");
        QTRY_COMPARE(checked(items("menuItem")), "✓跟随系统 中文 English");
        QTest::qWait(100);
        shot("settings-languages");
        QQuickItem* row = items("menuItem")[0];  // 右边与按钮对齐，在它的下面
        const QRectF list = row->mapRectToScene(row->boundingRect()), button = item("chooseLanguage")->mapRectToScene(item("chooseLanguage")->boundingRect());
        QCOMPARE(list.right() + 4, button.right());
        QVERIFY(list.top() > button.bottom());
        press("Esc");  // 只收起列表
        QTRY_VERIFY(items("menuItem").isEmpty() || !items("menuItem")[0]->isVisible());
        QTRY_VERIFY(ready("settings"));
        click("chooseLanguage");
        QTRY_VERIFY(language("English"));
        QTest::qWait(100);
        press("Down");  // 从正在用的一项开始
        press("Down");
        press("Return");
        QTRY_COMPARE(item("chooseLanguage")->property("text").toString(), "English  ▾");
        QTRY_VERIFY(ready("settings"));
        QVERIFY(file().contains("\"language\": \"en\""));
        QCOMPARE(textOf("chooseLayout"), "更换…");  // 现在的窗口不变
        press("Esc");
        QTRY_VERIFY(!item("settings"));
        reopen("zh");
        QCOMPARE(Translator::current()->language(), "en");
        QCOMPARE(api()->catalog()->mod("note")->title, "Note");
        api()->call("settings.show");
        QTRY_VERIFY(ready("settings"));
        QCOMPARE(textOf("chooseLayout"), "Change…");
        QTest::qWait(100);
        pick("中文");
        QTRY_VERIFY(file().contains("\"language\": \"zh\""));
        QTRY_COMPARE(item("chooseLanguage")->property("text").toString(), "中文  ▾");
        pick("System");
        QTRY_COMPARE(item("chooseLanguage")->property("text").toString(), "System  ▾");
        QTRY_VERIFY(!file().contains("language"));
        write("settings.json", R"({ "language": "ja" })");  // 还没有译文的，显示它的编号
        QTRY_COMPARE(item("chooseLanguage")->property("text").toString(), "ja  ▾");
        write("settings.json", "{}");
        QTRY_COMPARE(item("chooseLanguage")->property("text").toString(), "System  ▾");
        press("Esc");
        QTRY_VERIFY(!item("settings"));
        reopen("zh");
        QCOMPARE(api()->catalog()->mod("note")->title, "笔记");
        QCOMPARE(problem(), QString());
    }

    // 以后语言多了：列表放不下时可以滚动，打开时看得到正在用的
    void manyLanguages() {
        installMod("many", "\"area\": \"right\"",
                   "Panel { id: root; focusItem: menu; property int got: -1\n"
                   "TextButton { id: button; objectName: \"manyButton\"; anchors.right: parent.right; text: \"40\"\n"
                   "onClicked: menu.openBelow(button, Array.from({ length: 40 }, (_, i) => ({ text: \"L\" + i, checked: i === 30, run: () => root.got = i }))) }\n"
                   "PopupMenu { id: menu; objectName: \"manyMenu\"; anchors.fill: parent } }\n");
        QTRY_VERIFY(api()->catalog()->mod("many"));
        api()->open("many");
        QTRY_VERIFY(shown("manyButton"));
        QTest::qWait(200);
        QQuickItem* panel = item("manyMenu")->parentItem();
        const auto visible = [&](const QString& text) {
            QQuickItem* row = language(text);
            QQuickItem* view = item("menuView");
            if (!row || !view) return false;
            const QRectF r = row->mapRectToItem(view, row->boundingRect());
            return r.top() > -1 && r.bottom() < view->height() + 1;
        };
        click("manyButton");
        QTRY_VERIFY(visible("L30"));
        QVERIFY(!visible("L0") && item("menuView")->height() < panel->height());
        QTest::qWait(100);
        QVERIFY(item("menuView")->mapToScene({0, 0}).y() > item("manyButton")->mapToScene({0, 28}).y());  // 没有盖住按钮
        QVERIFY(language("L30")->property("selected").toBool());
        const QPoint l28 = language("L28")->mapToScene({40, 14}).toPoint();
        QTest::mouseMove(win_, l28);
        QTest::mouseMove(win_, l28 + QPoint(3, 0));
        QTRY_VERIFY(language("L28")->property("selected").toBool());  // 鼠标移过去时跟着它
        shot("menu-long");
        QTest::mouseClick(win_, Qt::LeftButton, {}, language("L30")->mapToScene({40, 14}).toPoint());
        const auto got = [&] {
            for (QQuickItem* i = item("manyMenu"); i; i = i->parentItem())
                if (const QVariant v = i->property("got"); v.isValid()) return v.toInt();
            return -2;
        };
        QTRY_COMPARE(got(), 30);
        click("manyButton");
        QTRY_VERIFY(visible("L30"));
        QTest::qWait(100);
        for (int i = 0; i < 10; ++i) press("Down");  // 到最后一项以后回到第一项
        QTRY_VERIFY(visible("L0"));
        press("Up");
        QTRY_VERIFY(visible("L39"));
        press("Return");
        QTRY_COMPARE(got(), 39);
        click("manyButton");
        QTRY_VERIFY(visible("L30"));
        QTest::qWait(100);
        const QPoint at = item("menuView")->mapToScene({40, 40}).toPoint();
        for (int i = 0; i < 40 && !visible("L0"); ++i) {
            QWheelEvent wheel(at, win_->mapToGlobal(at), {}, {0, 240}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(win_, &wheel);
            QTest::qWait(30);
        }
        QVERIFY(visible("L0"));
        press("Esc");
        QCOMPARE(problem(), QString());
        QMetaObject::invokeMethod(panel, "close");
        QTRY_VERIFY(!item("manyMenu"));
    }

    // 没有这种语言的译文时用英文的
    void otherLanguage() {
        reopen("de_DE.UTF-8");
        QCOMPARE(Translator::current()->language(), "de");
        QCOMPARE(api()->catalog()->mod("note")->title, "Note");
        QCOMPARE(QCoreApplication::translate("Main", "新建"), "New");
    }

    // 各个临时界面
    void windows() {
        check("terminal");
        const QList<QPair<const char*, const char*>> all = {
            {"mod.menu", "modMenu"}, {"settings.show", "settings"}, {"help.show", "help"}, {"layout.choose", "layoutList"},
            {"style.adjust", "styleList"}, {"workspace.new", "newWorkspace"}, {"file.open", "fileFinder"}, {"worktree.manage", nullptr}, {"agent.guide", nullptr}};
        for (const auto& [function, name] : all) {
            QVariantMap input;
            if (QString(function) == "worktree.manage" || QString(function) == "workspace.new") input["folder"] = QDir::currentPath();
            if (QString(function) == "agent.guide") input["about"] = "confirm";
            api()->call(function, input);
            if (name) QTRY_VERIFY2(shown(name), name);
            QTest::qWait(300);
            check(function);
            if (QTest::currentTestFailed()) return;
            press("Esc");
            QTRY_VERIFY(findView());
        }
        QCOMPARE(problem(), QString());
    }

    // 工作区里的面板，包括其中的网页
    void panels() {
        write("../project/readme.md", "# Title\n\n![x](none.png)\n");
        write("../project/a.txt", "one\n");
        const QString folder = dir_.path() + "/project";
        for (const QStringList& args : {QStringList{"init", "-q"}, {"add", "."}})
            QCOMPARE(QProcess::execute("git", QStringList{"-C", folder} + args), 0);
        workspaces_->create({{"folder", folder}});
        QTRY_VERIFY(workspaces_->current() && workspaces_->current()->folder() == folder);
        QTRY_VERIFY(findView());
        for (const char* mod : {"editor", "review", "note"}) {
            api()->open(mod);
            QTRY_VERIFY2(inBar(mod, "barTitle"), mod);
            QTest::qWait(600);
            check(mod);
            if (QTest::currentTestFailed()) return;
        }
        api()->call("text.edit", {{"file", folder + "/readme.md"}});
        QTRY_VERIFY(shown("editorMode-1"));
        QTRY_COMPARE_WITH_TIMEOUT(askPage("editorPage", "qsTr('这个文件不能写入')").toString(), "This file cannot be written", 15000);
        click("editorMode-1");
        QTRY_VERIFY(askPage("editorPage", "document.body.innerText").toString().contains("Image not found: none.png"));
        check("preview");
        api()->call("help.show");
        QTRY_VERIFY(shown("help"));
        check("help-editor");
        press("Esc");
        QCOMPARE(problem(), QString());
    }

    // 别人的 mod：没有译文时显示它自己的文字，加上以后立即用译文，不影响别的
    void otherMods() {
        installMod("mine", "\"area\": \"right\", \"description\": \"我的说明\"",
                   "Panel { title: qsTr(\"我的标题\"); Text { objectName: \"mineText\"; color: \"white\"; text: qsTr(\"还有 %1 个\").arg(3) }\n"
                   "Text { objectName: \"mineClose\"; y: 40; color: \"white\"; text: qsTr(\"关闭\") }\n"
                   "Text { objectName: \"mineOwn\"; y: 80; color: \"white\"; text: qsTr(\"关闭\", \"mine\") } }\n");
        QTRY_VERIFY(api()->catalog()->mod("mine"));
        api()->open("mine");
        QTRY_COMPARE(textOf("mineText"), "还有 3 个");
        QCOMPARE(textOf("mineClose"), "Close");  // 自带的已经有这一句
        write("mods/mine/i18n/en.json", R"({ "还有 %1 个": "%1 left", "关闭": "Shut", "我的标题": "My title", "我的说明": "My description" })");
        QTRY_COMPARE(textOf("mineText"), "3 left");
        QCOMPARE(textOf("mineClose"), "Close");
        QCOMPARE(textOf("mineOwn"), "Shut");
        QTRY_COMPARE(inBar("mine", "barTitle")->property("text").toString(), "My title");
        write("mods/mine/i18n/en.json", "{ 1 }");
        QTRY_VERIFY(problem().contains("i18n/en.json"));
        QVERIFY2(problem().endsWith("Syntax error near line 1"), qPrintable(problem()));  // 后台程序的提示也是英文
        QVERIFY(QFile::remove(config() + "/mods/mine/i18n/en.json"));
        QTRY_COMPARE(textOf("mineText"), "还有 3 个");
    }
};

CERDR_TEST_MAIN(TranslationTest)
#include "translation_test.moc"
