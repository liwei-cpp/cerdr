// mod：加载和替换、layout、工具栏、触发规则、示例。
#include <QDesktopServices>
#include <QDirIterator>
#include <QImage>
#include <QQmlComponent>
#include <csignal>
#include <ctime>

#include "panel.h"
#include "window_test.h"

class ModsTest : public WindowTest {
    Q_OBJECT
    QUrl opened_;  // 最近一次交给浏览器的网址

    static constexpr int kBundled = 2;  // 自带的 mod 中能单独打开的：终端和审阅

    // 关闭它的面板并删除，键盘回到终端
    void uninstall(const QString& mod) {
        for (QObject* p : workspaces_->current()->panels()->items())
            if (auto* i = static_cast<PanelInfo*>(p); i->mod() == mod) i->close();
        QVERIFY(QDir(config() + "/mods/" + mod).removeRecursively());
        QTRY_VERIFY(!CerdrApi::of(engine_.get())->catalog()->mod(mod));
        QTRY_COMPARE(workspaces_->current()->panels()->count(), 1);
        QTRY_VERIFY(findView());
    }

public slots:
    void openedUrl(const QUrl& url) { opened_ = url; }

private slots:
    // 换掉自带的列表，改坏，修好，再卸载
    void replaceList() {
        const QString shell = current();
        const auto list = [](const QString& text) {
            return QStringLiteral("Panel { Text { objectName: \"mine\"; text: \"%1 \" + Cerdr.workspaces.count } }\n").arg(text);
        };
        const QString fields = "\"provides\": [\"workspace.list\"], \"scope\": \"window\"";
        QVERIFY(item("row-" + shell));
        installMod("my-list", fields, "Panel {\n  oops\n}\n");  // 第一次就有错误，继续用自带的
        QTRY_VERIFY2(problem().contains("my-list") && problem().contains("Main.qml 第"), qPrintable(problem()));
        QVERIFY(item("row-" + shell));
        shot("mod-error");

        installMod("my-list", fields, list("version-1"));
        QTRY_COMPARE(textOf("mine"), "version-1 1");
        QCOMPARE(problem(), QString());  // 改好后不再提示
        QVERIFY(!item("row-" + shell));
        QTRY_VERIFY(findView());  // 焦点仍在终端里
        shot("mod-list");

        installMod("my-list", fields, "Panel { nonsense: 1 }\n");
        QTRY_VERIFY2(problem().contains("nonsense"), qPrintable(problem()));
        QCOMPARE(textOf("mine"), "version-1 1");  // 保留上一个可用版本
        installMod("my-list", fields, list("version-2"));
        QTRY_COMPARE(textOf("mine"), "version-2 1");
        type("echo still-here");
        QTRY_VERIFY(shows("\nstill-here"));

        engine_.reset();  // 安全模式只使用自带的
        openWindow(true);
        QTRY_VERIFY(item("row-" + shell));
        QVERIFY(!item("mine") && win_->title().contains("安全模式"));
        engine_.reset();
        openWindow();
        QTRY_COMPARE(textOf("mine"), "version-2 1");

        // 随项目提供的示例能够使用
        QVERIFY(QDir(config() + "/mods/my-list").removeRecursively());
        for (const char* name : {"Main.qml", "mod.json"}) {
            QFile f(QStringLiteral(CERDR_EXAMPLES "/mods/compact-list/") + name);
            QVERIFY(f.open(QIODevice::ReadOnly));
            write(QStringLiteral("mods/compact-list/") + name, QString::fromUtf8(f.readAll()));
        }
        QTRY_VERIFY(item("compact-" + shell));
        QCOMPARE(problem(), QString());
        shot("example-list");
        QVERIFY(QDir(config() + "/mods/compact-list").removeRecursively());
        QTRY_VERIFY(item("row-" + shell) && !item("compact-" + shell));
        QTRY_VERIFY(findView());
        QCOMPARE(current(), shell);
    }

    // 工作区中的其它面板：键盘焦点、切换、重新打开窗口、终端结束以后
    void panels() {
        const QString shell = current();
        installMod("my-notes", "\"area\": \"right\"",
                   "Panel {\n"
                   "  id: panel\n"
                   "  focusItem: edit\n"
                   "  dirty: edit.text !== \"\"\n"
                   "  Component.onCompleted: if (savedState) edit.text = savedState.text\n"
                   "  TextInput {\n"
                   "    id: edit\n"
                   "    objectName: \"notes\"\n"
                   "    anchors { fill: parent; margins: 8 }\n"
                   "    color: Cerdr.theme.text\n"
                   "    onTextEdited: panel.savedState = { text: text }\n"
                   "  }\n"
                   "}\n");
        QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod("my-notes"));
        run("printf agent-C; read x");
        const QString agent = current();
        const int wide = view_->columns();
        openPanel({{"mod", "my-notes"}});
        QTRY_VERIFY(item("notes"));
        QTRY_VERIFY(view_->columns() < wide);  // 让出了右侧
        QVERIFY(findView());
        QTest::mouseClick(win_, Qt::LeftButton, {}, item("notes")->mapToScene({20, 10}).toPoint());
        QTRY_VERIFY(item("notes")->hasActiveFocus());
        for (const char c : QByteArray("draft")) QTest::keyClick(win_, c);
        QTRY_COMPARE(textOf("notes"), "draft");
        QVERIFY(!shows("draft"));
        shot("panels");

        workspace(shell)->select();
        QTRY_VERIFY(findView());
        QCOMPARE(textOf("notes"), QString());
        workspace(agent)->select();
        QTRY_VERIFY(item("notes")->hasActiveFocus());  // 焦点也与离开时一致
        QCOMPARE(textOf("notes"), "draft");
        // 转到一个面板时它得到键盘，即使键盘在同一刻刚刚移到终端，窗口还没有来得及处理
        findView();
        for (QObject* p : workspace(agent)->panels()->items())
            if (auto* one = static_cast<PanelInfo*>(p); one->mod() == "my-notes") {
                view_->forceActiveFocus();
                one->show();
            }
        QTest::qWait(200);
        QVERIFY2(item("notes")->hasActiveFocus(), qPrintable(focused()));

        QTest::qWait(400);  // 等状态保存
        engine_.reset();
        openWindow();
        QTRY_COMPARE(current(), agent);
        QTRY_COMPARE(textOf("notes"), "draft");

        // 用工具栏的按钮关闭，同样先确认
        QTRY_VERIFY(item("button-my-notes"));
        click("button-my-notes");
        QTRY_VERIFY(!win_->property("asking").isNull() && win_->property("asking").value<QObject*>());
        QCOMPARE(textOf("notes"), "draft");
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!win_->property("asking").value<QObject*>());
        QCOMPARE(workspace(agent)->panels()->count(), 2);

        // agent 结束后面板仍在，关闭它之后工作区消失
        view_->link()->send({{"t", "term.text"}, {"term", info(agent)->address()}, {"text", "\n"}});
        QTRY_VERIFY(workspace(agent) && !workspace(agent)->terminal());
        QCOMPARE(textOf("notes"), "draft");
        QTRY_VERIFY(item("notes")->hasActiveFocus());
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTRY_COMPARE(closing(), agent);  // 有未提交的内容，先确认
        QTRY_VERIFY(!item("notes")->hasActiveFocus());
        QVERIFY2(question().endsWith("”？\n有还没有保存的内容"), qPrintable(question()));  // 这个 mod 没有说明
        agree();
        QTRY_COMPARE(order(), QStringList{shell});
        QTRY_VERIFY(findView());
    }

    // 底部的提示：刚出现就切换工作区时留着，过一会儿再切换就清除
    void noticeStays() {
        const QString shell = current();
        run("cat");
        const QString other = current();
        CerdrApi::of(engine_.get())->notify("说明");
        workspace(shell)->select();
        QTRY_COMPARE(current(), shell);
        QCOMPARE(problem(), "说明");
        QTest::qWait(2100);
        QCOMPARE(problem(), "说明");
        workspace(other)->select();
        QTRY_COMPARE(current(), other);
        QTRY_COMPARE(problem(), QString());
        CerdrApi::of(engine_.get())->link()->request("workspace.close", {{"workspace", other}}, nullptr);
        QTRY_COMPARE(current(), shell);
        QTRY_VERIFY(findView());
    }

    // 直接打开的 mod 也有标题栏：名字、放大、关闭，可以拖动。打不开的也能这样关闭
    void barOfOpenedMods() {
        const QString shell = current();
        installMod("plain", "\"area\": \"right\"", "Panel { Text { objectName: \"plain\"; text: \"ok\" } }\n");
        QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod("plain"));
        CerdrApi::of(engine_.get())->open("plain");
        QTRY_VERIFY(item("plain") && item("panelBar"));
        QTRY_VERIFY(inBar("plain", "barTitle") && inBar("plain", "barTitle")->property("text") == "plain");
        QCOMPARE(items("panelBar").size(), 2);  // 旁边的终端也有
        QVERIFY(findView());  // 它不需要键盘，仍在终端里
        shot("plain-bar");

        // 拖到终端的下面
        const auto place = [&] { return item("plain")->mapToScene({0, 0}); };
        const QPointF before = place();
        const QPoint from = inBar("plain", "barTitle")->mapToScene({5, 5}).toPoint(), to = view_->mapToScene({view_->width() / 2, view_->height() - 10}).toPoint();
        QTest::mousePress(win_, Qt::LeftButton, {}, from);
        for (int k = 1; k <= 8; ++k) QTest::mouseMove(win_, from + (to - from) * k / 8, 5);
        QTRY_VERIFY(item("shadow") && item("shadow")->isVisible());  // 松手后就在阴影的位置，还没有出现时不移动
        QTest::mouseRelease(win_, Qt::LeftButton, {}, to);
        QTRY_VERIFY(place().x() < before.x() - 100 && place().y() > before.y() + 100);
        QTest::qWait(50);

        clickBar("plain", "closePanel");
        QTRY_COMPARE(workspace(shell)->panels()->count(), 1);
        QTRY_VERIFY(findView());
        QVERIFY(!item("panelBar") || !item("panelBar")->isVisible());
        CerdrApi::of(engine_.get())->call("layout.restore");

        // 第一次打开就有错误。错误在它使用的另一个文件里时，说明是那里
        write("mods/plain/Helper.qml", "import QtQuick\nItem { oops: 1 }\n");
        installMod("plain", "\"area\": \"right\"", "Panel { Helper {} }\n");
        QTest::qWait(300);
        CerdrApi::of(engine_.get())->open("plain");
        QTRY_VERIFY2(problem().contains("Helper.qml 第 2 行") && problem().contains("oops"), qPrintable(problem()));
        QTRY_VERIFY(inBar("plain", "barTitle") && inBar("plain", "barTitle")->property("text") == "plain");
        QTest::qWait(50);
        clickBar("plain", "closePanel");
        QTRY_COMPARE(workspace(shell)->panels()->count(), 1);
        uninstall("plain");
    }

    // 没有终端的 mod 也能报告自己在做什么，与 agent 一样显示在列表中
    void statusOfMods() {
        const QString shell = current();
        const auto shown = [&] { return agentLines().join(" / "); };
        const auto* theme = CerdrApi::of(engine_.get())->theme();
        installMod("runner", "\"area\": \"right\"",
                   "Panel {\n  objectName: \"runner\"\n  property string now\n"
                   "  status: ({ state: now, text: \"三项测试\", progress: 40 })\n}\n");
        QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod("runner"));
        CerdrApi::of(engine_.get())->open("runner");
        QTRY_VERIFY(item("runner"));
        const auto say = [&](const char* state) { item("runner")->setProperty("now", state); };
        QCOMPARE(shown(), "");
        say("working");
        QTRY_COMPARE(shown(), "工作中 / runner 40%");
        QCOMPARE(dot(shell), theme->working());
        QCOMPARE(waiting(), QStringList());
        say("blocked");
        QTRY_COMPARE(shown(), "等你处理 / runner");
        QCOMPARE(dot(shell), theme->waiting());
        QCOMPARE(waiting(), QStringList{shell});
        shot("mod-status");
        say("unusable");  // 只由 cerdr 设置
        QTRY_COMPARE(shown(), "");
        say("done");  // 用户正看着，不用提醒
        QTRY_COMPARE(shown(), "空闲 / runner");
        QCOMPARE(dot(shell).alpha(), 0);
        QCOMPARE(waiting(), QStringList());

        // 用户在别的工作区时完成，看到以后不再提醒
        say("working");
        workspaces_->create({{"folder", "/"}});
        QTRY_VERIFY(current() != shell && findView());
        const QString other = current();
        say("done");
        QTRY_COMPARE(shown(), "已完成 / runner");
        QCOMPARE(waiting(), QStringList{shell});
        QTest::keyClick(win_, Qt::Key_J, kCtrlShift);
        QTRY_COMPARE(current(), shell);
        QTRY_COMPARE(shown(), "空闲 / runner");
        workspace(other)->select();
        QTRY_VERIFY(current() == other && findView());
        QCOMPARE(shown(), "空闲 / runner");
        say("error");
        QTRY_COMPARE(shown(), "等你处理 / runner 出错");
        workspaces_->closeNow(workspace(other));
        QTRY_COMPARE(current(), shell);
        uninstall("runner");
        QTRY_COMPARE(shown(), "");
        QCOMPARE(waiting(), QStringList());
    }

    // mod 里的网页：看见时才启动，准备好以前记下要告诉它的，网址交给 cerdr 打开，意外结束后重新载入，反复几次以后不再载入
    void webPage() {
        write("mods/my-page/page.html",
              "<!DOCTYPE html><a href=\"https://a.cn/x\" target=\"_blank\" style=\"position: fixed; inset: 0\">x</a>"
              "<script src=\"qrc:///qtwebchannel/qwebchannel.js\"></script><script>"
              "let host, cerdr; const said = [], page = { add(x) { said.push(x); host.heard(said.join()) } };"
              "new QWebChannel(qt.webChannelTransport, c => { ({ host, cerdr } = c.objects); cerdr.ready() })</script>");
        installMod("my-page", "\"area\": \"right\"",
                   "Panel {\n  id: root\n  objectName: \"myPanel\"\n  property string heard\n  property bool open: false\n"
                   "  QtObject { id: backend; function heard(all) { root.heard = all } }\n"
                   "  WebPage {\n    id: web\n    objectName: \"myPage\"\n    anchors.fill: parent\n    visible: root.open\n"
                   "    page: Qt.resolvedUrl(\"page.html\")\n    host: backend\n    onRestarted: tell(\"add\", \"again\")\n  }\n"
                   "  Component.onCompleted: web.tell(\"add\", \"one\")\n}\n");
        QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod("my-page"));
        openPanel({{"mod", "my-page"}});
        QTRY_VERIFY(item("myPage"));
        const auto heard = [&] { return item("myPanel")->property("heard").toString(); };
        const auto process = [&]() -> qint64 { auto* view = item("myPage")->property("view").value<QQuickItem*>(); return view ? view->property("renderProcessPid").toLongLong() : 0; };
        QTest::qWait(300);
        QVERIFY(!item("myPage")->property("view").value<QQuickItem*>());  // 建立了就会启动进程
        QCOMPARE(heard(), "");
        item("myPanel")->setProperty("open", true);
        QTRY_COMPARE_WITH_TIMEOUT(heard(), "one", 10000);

        opened_.clear();
        QDesktopServices::setUrlHandler("https", this, "openedUrl");
        QTest::qWait(300);  // 网页还没有画出来时，点击没有作用
        QTest::mouseClick(win_, Qt::LeftButton, {}, middle("myPage"));
        QTRY_COMPARE(opened_, QUrl("https://a.cn/x"));
        QDesktopServices::unsetUrlHandler("https");

        for (int i = 0; i < 4; ++i) {
            QTRY_VERIFY_WITH_TIMEOUT(item("myPage")->property("ready").toBool() && process() > 0, 10000);
            QVERIFY(!item("myPage")->property("broken").toBool());
            item("myPanel")->setProperty("heard", "");
            ::kill(pid_t(process()), SIGKILL);
            if (i < 3) QTRY_COMPARE_WITH_TIMEOUT(heard(), "again", 10000);
        }
        QTRY_VERIFY(item("myPage")->property("broken").toBool());
        QTest::qWait(500);
        QCOMPARE(heard(), "");
        QCOMPARE(problem(), "");
        uninstall("my-page");
    }

    // 别人的 mod 也能显示 Markdown：代码的颜色、流程图、图片和链接，文档中的脚本不运行。网页与 docs/writing-mods.md 中的例子相同
    void markdownPage() {
        QFile doc(QStringLiteral(CERDR_DOCS "/writing-mods.md"));
        QVERIFY(doc.open(QIODevice::ReadOnly));
        const QString all = QString::fromUtf8(doc.readAll());
        const qsizetype from = all.indexOf("### 显示 Markdown");
        const auto example = [&](const QString& kind) {
            const qsizetype at = all.indexOf("```" + kind + "\n", from) + kind.size() + 4;
            return all.mid(at, all.indexOf("```", at) - at);
        };
        QVERIFY(from > 0 && example("html").contains("markdown.js"));
        write("mods/my-doc/page.html", "<!DOCTYPE html><meta charset=\"utf-8\">" + example("html"));
        write("mods/my-doc/page.js", example("js"));
        QImage picture(80, 40, QImage::Format_RGB32);
        picture.fill(QColor("#e53935"));
        QVERIFY(QDir().mkpath(dir_.path() + "/docs") && picture.save(dir_.path() + "/docs/红 1.png"));
        installMod("my-doc", "\"area\": \"right\"",
                   "Panel {\n  id: root\n  objectName: \"myDoc\"\n  property string went\n"
                   "  function show(text, folder) { web.tell(\"show\", text, folder, root.fileUrl(folder + \"/\")) }\n"
                   "  QtObject { id: backend; function follow(url, path, line) { root.went = [url, path, line].join() } }\n"
                   "  WebPage { id: web; objectName: \"docPage\"; anchors.fill: parent; page: Qt.resolvedUrl(\"page.html\"); host: backend }\n}\n");
        QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod("my-doc"));
        openPanel({{"mod", "my-doc"}});
        QTRY_VERIFY(item("myDoc"));
        QString text = "# 标题\n\n[代码](src/x.cpp#L3) [网址](https://example.com/?q=1)\n\n```cpp\nint x;  // 注释\n```\n\n"
                       "```mermaid\nflowchart LR\n  A[开始] --> B[结束]\n```\n\n![红色](<红 1.png>) ![没有](none.png)\n\n"
                       "<script>window.hacked = 1</script><img src=x onerror=\"window.hacked = 2\">\n\n";
        for (int i = 0; i < 60; ++i) text += "一段\n\n";
        const QString folder = QFileInfo(dir_.path()).canonicalFilePath() + "/docs";
        QMetaObject::invokeMethod(item("myDoc"), "show", QVariant(text), QVariant(folder));
        const auto page = [&](const QString& code) { return askPage("docPage", code).toString(); };
        QTRY_COMPARE_WITH_TIMEOUT(page("document.querySelector('h1')?.textContent"), "标题", 15000);
        QVERIFY(page("document.querySelectorAll('.hljs-comment').length") != "0");
        QTRY_COMPARE_WITH_TIMEOUT(page("document.querySelector('.diagramPicture svg')?.textContent.includes('开始') ? 1 : 0"), "1", 10000);
        QTRY_COMPARE(page("document.querySelector('img[alt=\"红色\"]').naturalWidth"), "80");
        QTRY_COMPARE(page("document.querySelectorAll('span.noImage').length"), "2");
        QCOMPARE(page("String(window.hacked)"), "undefined");
        QTest::qWait(200);
        shot("markdown-page");
        const auto follow = [&](int n) {
            const QVariantList at = askPage("docPage", QStringLiteral("(r => [r.x + r.width / 2, r.y + r.height / 2])(document.querySelectorAll('p a')[%1].getBoundingClientRect())").arg(n)).toList();
            QTest::mouseClick(win_, Qt::LeftButton, {}, item("docPage")->mapToScene({at.value(0).toDouble(), at.value(1).toDouble()}).toPoint());
        };
        follow(0);
        QTRY_COMPARE(item("myDoc")->property("went").toString(), "," + folder + "/src/x.cpp,3");
        follow(1);
        QTRY_COMPARE(item("myDoc")->property("went").toString(), "https://example.com/?q=1,,0");
        QCOMPARE(page("view.topLine()"), "0");
        page("view.scrollTo(41); 1");
        QTRY_COMPARE(page("Math.round(view.topLine())"), "41");
        press("Ctrl+F");
        QTRY_VERIFY(item("webFind") && item("webFind")->isVisible());
        press("Esc");
        QCOMPARE(problem(), "");
        uninstall("my-doc");
    }

    // 写明可以使用的 Qt 模块都能载入
    void qtModules() {
        QFile list(QStringLiteral(CERDR_SCRIPTS "/qt-modules.txt"));
        QVERIFY(list.open(QIODevice::ReadOnly));
        int n = 0;
        for (const QString& name : QString::fromUtf8(list.readAll()).split('\n', Qt::SkipEmptyParts)) {
            if (name.startsWith('#')) continue;
            QQmlComponent one(engine_.get());
            one.setData("import QtQml\nimport " + name.toUtf8() + "\nQtObject {}\n", QUrl());
            QVERIFY2(one.isReady(), qPrintable(one.errorString()));
            ++n;
        }
        QVERIFY(n > 8);
    }

    // 显示终端的 mod 重新加载时，新的已经打开，旧的才离开。终端仍然显示在窗口里，输入、大小和颜色都继续更新
    void reloadedTerminalMod() {
        const auto install = [&](const char* mark) {
            installMod("my-term", "\"area\": \"main\", \"provides\": [\"terminal.open\"], \"multiple\": true",
                       QStringLiteral("Panel {\n  id: root\n  focusItem: view\n  background: view.background\n  Item { objectName: \"%1\" }\n"
                                      "  TerminalView { id: view; objectName: \"terminal\"; anchors.fill: parent; term: root.input.term; filled: false }\n}\n").arg(mark));
        };
        const QString shell = current();
        install("one");
        QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod("my-term"));
        run("stty -echo; while read x; do echo \"got $x $(stty size)\"; done");
        const QString id = current();
        QTRY_VERIFY(item("one") && findView());
        type("first");
        QTRY_VERIFY(shows("got first"));
        install("two");
        QTRY_VERIFY(item("two") && !item("one") && findView());
        type("second");
        QTRY_VERIFY(shows("got second"));
        const auto columns = [&] { return view_->property("size").toMap()["cols"].toInt(); };
        const int wide = columns();
        openPanel({{"mod", "review"}, {"input", QJsonObject{{"repo", dir_.path()}}}});
        QTRY_VERIFY(columns() < wide - 20);
        QTest::qWait(150);  // 大小连续变化时，稍等再通知终端
        type("third");
        QTRY_VERIFY(shows("got third"));
        QVERIFY2(shows(QString(" %1").arg(columns())), qPrintable(view_->plainText()));
        write("settings.json", "{ \"theme\": { \"terminalBackground\": \"#10203080\" } }");
        QTRY_COMPARE(view_->background().name(QColor::HexArgb), "#80102030");
        write("settings.json", "{}");
        workspaces_->closeNow(workspace(id));
        QTRY_COMPARE(current(), shell);
        uninstall("my-term");
    }

    // mod 可以使用的按钮、输入框和弹出的框
    // 显示终端的 mod 与别的 mod 规则相同：用它报告的。从来没有写过 status 时，默认是其中终端的状态
    void statusOfTerminalMods() {
        const auto install = [&](const char* id, const char* status) {
            installMod(id, "\"area\": \"main\", \"provides\": [\"terminal.open\"], \"multiple\": true",
                       QStringLiteral("Panel {\n  id: root\n  objectName: \"%1\"\n  property string now\n  focusItem: view\n%2\n"
                                      "  TerminalView { id: view; objectName: \"terminal\"; anchors.fill: parent; term: root.input.term }\n}\n").arg(id, status));
            QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod(id));
        };
        const auto status = [&](const char* key) { return workspaces_->current()->status()[key].toString(); };
        const QString blocked = report("state=blocked:kind=permission:app=demo") + "cat";
        const QString shell = current();
        install("silent-term", "");
        run(blocked);
        QVERIFY(item("silent-term"));
        QTRY_COMPARE(status("state"), "blocked");
        QCOMPARE(status("kind"), "permission");
        const auto remove = [&](const char* mod) {
            workspaces_->closeNow(workspaces_->current());
            QTRY_COMPARE(current(), shell);
            uninstall(mod);
        };
        remove("silent-term");
        install("own-term", "  status: now ? { state: now, text: \"自己报告\" } : {}");
        run(blocked);
        const QString own = current();
        QVERIFY(item("own-term"));
        QTRY_COMPARE(info(own)->status().state, "blocked");
        QCOMPARE(status("state"), "");
        item("own-term")->setProperty("now", "working");
        QTRY_COMPARE(status("state"), "working");
        QCOMPARE(status("text"), "自己报告");

        // 没有状态的终端：别的内容有变化时，不通知状态有变化
        TerminalInfo* plain = info(shell);
        const Status before = plain->status();
        int changed = 0;
        const auto counting = connect(plain, &TerminalInfo::statusChanged, this, [&] { ++changed; });
        plain->rename("改名");
        QTRY_COMPARE(plain->name(), "改名");
        QCOMPARE(changed, 0);
        QCOMPARE(plain->status().state, before.state);
        plain->rename("");
        QTRY_COMPARE(plain->name(), "");
        disconnect(counting);
        remove("own-term");
    }

    void controlsForMods() {
        installMod("some-controls", "\"title\": \"控件\"",
                   "Panel {\n  id: root\n  objectName: \"controls\"\n  property string log\n  focusItem: field\n"
                   "  TextButton { objectName: \"behind\"; anchors.fill: parent; text: \"后面\"; onClicked: root.log += \"behind \" }\n"
                   "  PopupBox {\n    objectName: \"popup\"; box.objectName: \"box\"\n    anchors.fill: parent\n    boxWidth: 300; spacing: 10\n"
                   "    onPressedOutside: root.log += \"outside \"; onPressedInside: root.log += \"inside \"\n"
                   "    InputField { id: field; objectName: \"field\"; width: parent.width; hint: \"名称\"\n"
                   "      onAccepted: root.log += text + \" \"; Keys.onUpPressed: root.log += \"up \"; Keys.onEscapePressed: root.log += \"esc \" }\n"
                   "    TextButton { objectName: \"go\"; text: \"确定\"; primary: true; enabled: field.text !== \"\"; onClicked: root.log += \"go \" }\n"
                   "  }\n}\n");
        QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod("some-controls"));
        CerdrApi::of(engine_.get())->open("some-controls");
        QTRY_VERIFY(item("controls") && item("field")->hasActiveFocus());
        QCOMPARE(problem(), QString());
        const auto log = [&] { return item("controls")->property("log").toString(); };
        shot("controls");
        for (const char c : QByteArray("abc")) QTest::keyClick(win_, c);
        QCOMPARE(textOf("field"), "abc");
        for (const auto key : {Qt::Key_Return, Qt::Key_Up, Qt::Key_Escape}) QTest::keyClick(win_, key);
        QTRY_COMPARE(log(), "abc up esc ");
        const auto color = [&] { return item("go")->property("color").value<QColor>(); };
        QTest::mouseMove(win_, item("field")->mapToScene({5, 5}).toPoint());
        QTRY_VERIFY(color() != CerdrApi::of(engine_.get())->theme()->property("accent").value<QColor>());
        const QColor still = color();
        QTest::mouseMove(win_, middle("go"));
        QTRY_VERIFY(color() != still);  // 鼠标移到上面时变色，移开后恢复
        QTest::mouseMove(win_, item("field")->mapToScene({5, 5}).toPoint());
        QTRY_COMPARE(color(), still);
        click("go");
        QTRY_COMPARE(log(), "abc up esc go ");
        item("popup")->setVisible(false);  // 鼠标不动，按钮出现在它的下面
        QTRY_VERIFY(!item("go")->isVisible());
        QTest::qWait(50);
        item("popup")->setVisible(true);
        QTRY_VERIFY(color() != still);
        // 点击只到最上面的一层：不能用的按钮、框里的空白处和框外都不会点到后面的按钮
        item("field")->setProperty("text", "");
        QTRY_VERIFY(!item("go")->isEnabled());
        click("go");
        QTRY_COMPARE(log(), "abc up esc go inside ");
        const QPoint corner = item("box")->mapToScene({4, 4}).toPoint();
        QTest::mouseClick(win_, Qt::LeftButton, {}, corner);
        QTRY_COMPARE(log(), "abc up esc go inside inside ");
        QTest::mouseClick(win_, Qt::LeftButton, {}, corner - QPoint(20, 20));
        QTRY_COMPARE(log(), "abc up esc go inside inside outside ");
        item("popup")->setVisible(false);
        click("behind");
        QTRY_COMPARE(log(), "abc up esc go inside inside outside behind ");
        uninstall("some-controls");
    }

    // 底部的提示盖住了面板：点击它只关掉提示，不能同时点到下面看不见的东西
    void noticeTakesClicks() {
        installMod("under", "\"title\": \"下面\"",
                   "Panel {\n  id: root\n  objectName: \"under\"\n  property string log\n"
                   "  HoverHandler { id: over }\n  property alias over: over.hovered\n"
                   "  WheelHandler { onWheel: root.log += \"wheel \" }\n  TapHandler { onTapped: root.log += \"tap \" }\n}\n");
        QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod("under"));
        CerdrApi::of(engine_.get())->open("under");
        QTRY_VERIFY(item("under"));
        const auto log = [&] { return item("under")->property("log").toString(); };
        CerdrApi::of(engine_.get())->notify("一条提示");
        QTRY_VERIFY(item("notice")->isVisible());
        const QQuickItem* under = item("under");
        const QPoint at = under->mapToScene({under->width() / 2, under->height() - 10}).toPoint();
        QVERIFY(item("notice")->contains(item("notice")->mapFromScene(at)));
        const auto wheel = [&] {
            QWheelEvent e(at, win_->mapToGlobal(at), {}, {0, 120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(win_, &e);
        };
        QTest::mouseMove(win_, at);
        QTRY_COMPARE(win_->cursor().shape(), Qt::PointingHandCursor);
        QVERIFY(!item("under")->property("over").toBool());
        wheel();
        QTest::mouseClick(win_, Qt::LeftButton, {}, at);
        QTRY_VERIFY(!item("notice")->isVisible());
        QTest::qWait(50);
        QCOMPARE(log(), "");
        wheel();
        QTest::mouseClick(win_, Qt::LeftButton, {}, at);
        QTRY_COMPARE(log(), "wheel tap ");
        uninstall("under");
    }

    // layout 可以指定标题栏，以及画在每个面板上层的效果。后者只用来看，不影响使用面板
    void modsOnPanels() {
        const QString before = current();
        workspaces_->create({{"folder", "/usr"}});  // 会留下 agent 的状态，不能用公共的
        QTRY_VERIFY(current() != before && findView());
        const QString shell = current();
        auto* api = CerdrApi::of(engine_.get());
        const auto shown = [&](const char* name) {  // 其它工作区中的也在，只是看不见
            QList<QQuickItem*> all = items(name);
            all.removeIf([](const QQuickItem* i) { return !i->isVisible(); });
            return all;
        };
        copyTree(QStringLiteral(CERDR_EXAMPLES "/layouts/night"), "layouts/glow");
        // 有意做错的：接收鼠标和键盘，改变鼠标的样式
        write("layouts/glow/Greedy.qml",
                   "import QtQuick\nimport Cerdr\nPanel {\n  objectName: \"greedy\"\n  property int hits: 0\n  focusItem: keys\n"
                   "  MouseArea { id: keys; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.WaitCursor\n"
                   "    onPressed: hits++; onPositionChanged: hits++; Keys.onPressed: hits++; Component.onCompleted: forceActiveFocus() }\n"
                   "  Timer { running: true; interval: 1; onTriggered: late.model = 1 }\n"  // 加载以后才出现的
                   "  Repeater { id: late; model: 0; MouseArea { objectName: \"late\"; width: 5000; height: 5000; hoverEnabled: true\n"
                   "    cursorShape: Qt.WaitCursor; onPressed: hits++; onPositionChanged: hits++; onEntered: hits++ } }\n"
                   "  TapHandler { onTapped: hits++ }\n  HoverHandler { cursorShape: Qt.WaitCursor; onHoveredChanged: hits++ }\n}\n");
        installMod("below", "\"area\": \"right\"",
                   "Panel {\n  objectName: \"below\"\n  property int taps: 0\n  property string now\n  status: ({ state: now })\n"
                   "  property alias over: area.containsMouse\n  MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: taps++ }\n}\n");
        installMod("plain-bar", "\"scope\": \"panel\", \"provides\": [\"panel.bar\"]",
                   "Panel { objectName: \"plainBar\"; implicitHeight: 20 }\n");
        QTRY_VERIFY(api->catalog()->mod("plain-bar") && api->catalog()->mod("below"));
        api->open("below");
        QTRY_VERIFY(item("below"));
        QVERIFY(!item("glow") && !item("greedy"));  // 只由 layout 决定，安装以后不会自己出现

        const QString main = QStringLiteral(R"({ "panel": [%1] })");
        write("layouts/glow/layout.json", main.arg(R"({ "function": "panel.bar", "mod": "plain-bar" }, { "effect": "Glow.qml" }, { "effect": "Greedy.qml" })"));
        write("settings.json", R"({ "layout": "glow" })");
        QTRY_COMPARE(shown("glow").size(), 2);
        QTRY_COMPARE(shown("greedy").size(), 2);  // 列表和工具栏上没有
        QTRY_COMPARE(shown("late").size(), 2);
        QTRY_COMPARE(shown("plainBar").size(), 2);
        QVERIFY(!item("panelBar"));

        // 照常输入、点击，鼠标的样式也不变
        QTRY_VERIFY(findView());
        type("echo through");
        QTRY_VERIFY(shows("\nthrough"));
        const QPoint at = middle("below");
        QTest::mouseMove(win_, at + QPoint(5, 5));
        QTest::mouseMove(win_, at);
        QTRY_COMPARE(win_->cursor().shape(), Qt::PointingHandCursor);
        QVERIFY(item("below")->property("over").toBool());
        QTest::mouseClick(win_, Qt::LeftButton, {}, at);
        QCOMPARE(item("below")->property("taps").toInt(), 1);
        QTest::mouseMove(win_, view_->mapToScene({200, 200}).toPoint());
        QTRY_COMPARE(win_->cursor().shape(), Qt::IBeamCursor);
        for (const QQuickItem* i : shown("greedy")) QCOMPARE(i->property("hits").toInt(), 0);

        // 只有运行中的那个面板在动，结束后停止
        const auto glow = [&](const QString& mod) -> QQuickItem* {
            for (QQuickItem* i : shown("glow"))
                if (i->property("target").value<PanelInfo*>()->mod() == mod) return i;
            return nullptr;
        };
        const auto head = [&](const char* mod) { return glow(mod)->property("head").toReal(); };
        QCOMPARE(head("below"), 0.0);
        item("below")->setProperty("now", "working");
        QTRY_VERIFY(head("below") > 100);
        QCOMPARE(head("terminal"), 0.0);
        shot("glow");
        const QQuickItem* waiting = items("glowWaiting", glow("below")).value(0);
        QVERIFY(!waiting->isVisible());
        item("below")->setProperty("now", "blocked");
        QTRY_VERIFY(waiting->isVisible());
        shot("glow-waiting");
        const qreal stopped = head("below");
        QTest::qWait(150);
        QCOMPARE(head("below"), stopped);
        type(report("state=working") + "echo busy");  // 终端里的 agent 也一样
        QTRY_VERIFY(head("terminal") > 100);
        workspaces_->create({{"folder", "/"}});  // 看不见时不动
        QTRY_VERIFY(current() != shell && findView());
        QPointer<QQuickItem> hidden;
        for (QQuickItem* i : items("glow"))
            if (auto* t = i->property("target").value<PanelInfo*>(); t->workspace()->id() == shell && t->mod() == "terminal") hidden = i;
        QVERIFY(hidden && !hidden->isVisible());
        const qreal still = hidden->property("head").toReal();
        QTest::qWait(150);
        QCOMPARE(hidden->property("head").toReal(), still);
        WorkspaceInfo* const extra = workspaces_->current();
        workspace(shell)->select();
        workspaces_->closeNow(extra);
        QTRY_VERIFY(current() == shell && findView());
        type(report("state=idle") + "echo rest");
        QTRY_COMPARE(info(shell)->status().state, "idle");

        // 打不开时只是不显示，说明原因，面板照常使用；标题栏总是有
        write("layouts/glow/Greedy.qml", "import Cerdr\nPanel { oops: 1 }\n");
        QTRY_VERIFY2(problem().contains("“效果 glow/Greedy.qml”有错误"), qPrintable(problem()));
        QVERIFY(QDir(config() + "/mods/plain-bar").removeRecursively());
        QTRY_COMPARE(shown("panelBar").size(), 2);
        QTRY_VERIFY(!item("plainBar"));
        type("echo fine");
        QTRY_VERIFY(shows("\nfine"));
        write("layouts/glow/layout.json", main.arg(""));
        QTRY_VERIFY(!item("glow") && !item("greedy"));
        QVERIFY(QFile::remove(config() + "/settings.json"));
        QTRY_COMPARE(api->layout()["id"].toString(), "main");
        uninstall("below");
        workspace(before)->select();
        workspaces_->closeNow(workspace(shell));
        QTRY_VERIFY(current() == before && findView());
        QTRY_VERIFY2(problem().isEmpty(), qPrintable(problem()));
    }

    // 没有能用的 mod 时，面板中说明原因，可以重新加载。点击它以后，关闭的快捷键关闭的是它，不是终端
    void unusable() {
        const QString shell = current();
        auto* api = CerdrApi::of(engine_.get());
        api->watchdog()->setLimit(300);
        write("settings.json", "{ \"worktreeFolder\": \"/spin\" }");
        QTRY_VERIFY(api->settings().contains("worktreeFolder"));
        installMod("weak", "\"area\": \"right\"",
                   "Panel {\n  Text { objectName: \"weak\"; text: \"ok\" }\n"
                   "  Component.onCompleted: { while (Cerdr.settings.worktreeFolder) {} }\n}\n");
        QTRY_VERIFY(api->catalog()->mod("weak"));
        const auto broken = [&] { return item("unusable") && item("unusable")->isVisible(); };
        const auto opened = [&] {
            api->open("weak");
            QTRY_VERIFY(broken());
            QTest::qWait(50);  // 等画面排好
        };
        opened();
        QCOMPARE(textOf("unusableTitle"), "“weak”现在无法使用");
        QVERIFY2(textOf("unusableNote").contains("打开时一直没有响应"), qPrintable(textOf("unusableNote")));
        QCOMPARE(inBar("weak", "barTitle")->property("text").toString(), "weak");
        QVERIFY(problem() == textOf("unusableNote") && !item("notice")->isVisible());  // 不重复说明
        shot("unusable");
        QVERIFY(findView());  // 旁边的终端照常使用
        type("echo beside");
        QTRY_VERIFY(shows("\nbeside"));
        QCOMPARE(dot(shell).alpha(), 0);  // 只是其中一个面板
        QCOMPARE(waiting(), QStringList());

        click("unusableNote");
        QTRY_VERIFY(item("unusable")->hasActiveFocus() && !view_->hasActiveFocus());
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTRY_COMPARE(workspace(shell)->panels()->count(), 1);
        QCOMPARE(workspace(shell)->terminals().size(), 1);
        QTRY_VERIFY(findView());

        // 再试一次：还是不行时重新说明，好了就显示。用按钮和回车都可以
        opened();
        click("unusable-retry");
        QTRY_VERIFY(!broken());
        QTRY_VERIFY(broken());
        write("settings.json", "{}");
        QTRY_VERIFY(!api->settings().contains("worktreeFolder"));
        QTest::qWait(50);
        QVERIFY(broken());
        click("unusableNote");
        QTRY_VERIFY(item("unusable")->hasActiveFocus());
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_COMPARE(textOf("weak"), "ok");
        QVERIFY(!broken());
        QTRY_VERIFY(findView());  // 它不需要键盘，回到终端

        // 以它为主体的工作区，整个都不能用
        write("settings.json", "{ \"worktreeFolder\": \"/spin\" }");
        QTRY_VERIFY(api->settings().contains("worktreeFolder"));
        workspaces_->create({{"mod", "weak"}});
        QTRY_VERIFY(current() != shell && broken());
        QTRY_COMPARE(dot(current()), api->theme()->error());
        QCOMPARE(waiting(), QStringList());
        workspaces_->closeNow(workspace(current()));
        QTRY_COMPARE(current(), shell);
        api->watchdog()->setLimit(2000);
        uninstall("weak");
        QVERIFY(QFile::remove(config() + "/settings.json"));
        QTRY_VERIFY(!api->settings().contains("worktreeFolder"));
        QTRY_VERIFY(findView());
    }

    // mod 出错后换成别的，前一个保存的内容不交给后一个；修好后换回来，内容还在
    void replacedPanel() {
        const auto notes = [](const char* name) {
            return QStringLiteral("Panel {\n  Text { objectName: \"%1\"; text: savedState ? savedState.text : \"empty\" }\n"
                                  "  function keep() { savedState = { text: \"by %1\" } }\n}\n").arg(name);
        };
        const QString fields = "\"provides\": [\"x/notes\"]";
        installMod("first", fields, notes("first"));
        QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod("first"));
        installMod("second", fields, notes("second"));
        QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod("second"));
        const auto save = [&](const char* name) {
            return QMetaObject::invokeMethod(item(name)->parentItem(), "keep");
        };
        openPanel({{"function", "x/notes"}});
        QTRY_COMPARE(textOf("first"), "empty");
        QVERIFY(save("first"));
        QCOMPARE(textOf("first"), "by first");

        // 重新打开窗口时它已经坏了：换成另一个，并说明原因
        QTest::qWait(400);  // 等状态保存
        const auto version = [&] {
            const ModInfo* mod = CerdrApi::of(engine_.get())->catalog()->mod("first");
            return mod ? mod->revision : QString();
        };
        const QString good = version();
        engine_.reset();
        installMod("first", fields, "Panel { oops: 1 }\n");
        openWindow();
        QTRY_VERIFY(!version().isEmpty() && version() != good);  // 后台读到新的文件以后会再试一次
        QTRY_COMPARE(textOf("second"), "empty");
        QTRY_VERIFY2(problem().contains("“first”有错误") && problem().contains("oops"), qPrintable(problem()));
        QTRY_VERIFY(workspaces_->current()->openMods().contains("second") && !workspaces_->current()->openMods().contains("first"));
        QVERIFY(save("second"));

        installMod("first", fields, notes("first"));
        QTRY_COMPARE(textOf("first"), "by first");
        QCOMPARE(problem(), QString());
        QVERIFY(!item("second"));

        // 临时打开的界面同样能换
        installMod("my-menu", "\"provides\": [\"mod.menu\"], \"scope\": \"window\"", "Panel { oops: 1 }\n");
        QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod("my-menu"));
        QTRY_VERIFY(findView());
        QTest::keyClick(win_, Qt::Key_P, kCtrlShift);
        QTRY_VERIFY2(problem().contains("“my-menu”有错误"), qPrintable(problem()));
        QTRY_VERIFY(item("mod-first"));
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(findView());

        for (const char* name : {"first", "second", "my-menu"})
            QVERIFY(QDir(config() + "/mods/" + name).removeRecursively());
        QTRY_VERIFY(!CerdrApi::of(engine_.get())->catalog()->mod("my-menu"));
        QTRY_COMPARE(workspaces_->current()->openMods().size(), 2);
        const auto panel = static_cast<PanelInfo*>(workspaces_->current()->panels()->items().value(1));
        workspaces_->closePanel(panel);
        QTRY_COMPARE(workspaces_->current()->panels()->count(), 1);
        QTRY_VERIFY(findView());
    }

    // 工具栏、mod 菜单和触发规则
    void toolbarAndTriggers() {
        const QString shell = current();
        for (const QString& id : QDir(config() + "/mods").entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            QVERIFY(QDir(config() + "/mods/" + id).removeRecursively());  // 之前的测试装上的
        QTRY_COMPARE(CerdrApi::of(engine_.get())->mods().size(), kBundled);
        QTRY_VERIFY(item("button-terminal") && item("button-more"));
        const auto place = [&](const QString& name) { return middle(name).x(); };

        // layout 指定的按钮：在旁边再开一个终端，目录与当前的相同
        type("cd /usr/share");
        QTRY_COMPARE(info(shell)->cwd(), "/usr/share");
        click("button-terminal");
        QTRY_COMPARE(workspaces_->current()->terminals().size(), 2);
        TerminalInfo* second = workspaces_->current()->terminals()[1];
        QTRY_COMPARE(second->cwd(), "/usr/share");
        const auto focused = [&](const QString& address) {
            auto* v = qobject_cast<TerminalView*>(win_->activeFocusItem());
            return v && v->term() == address;
        };
        QTRY_VERIFY(focused(second->address()));  // 用户打开的，可以直接输入
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTRY_COMPARE(workspaces_->current()->terminals().size(), 1);
        QTRY_VERIFY(findView());

        // 从菜单中找到 mod 并打开，之后它有自己的按钮，再按一次关闭
        for (const char* name : {"notes", "alpha", "beta", "gamma"})
            installMod(name, "\"area\": \"right\"",
                       QStringLiteral("Panel { objectName: \"%1\"; Text { text: \"%1\"; color: Cerdr.theme.text } }\n").arg(name));
        QTRY_VERIFY(std::ranges::all_of(QStringList{"notes", "alpha", "beta", "gamma"}, [&](const QString& id) {
            return CerdrApi::of(engine_.get())->catalog()->mod(id); }));
        QTest::keyClick(win_, Qt::Key_P, kCtrlShift);
        QTRY_VERIFY(item("modFilter") && item("modFilter")->hasActiveFocus());
        QTRY_VERIFY(item("mod-notes") && item("mod-terminal"));  // 列表到绘制时才创建各行
        QVERIFY(!item("mod-workspaces"));
        QTest::qWait(50);
        shot("mod-menu");
        for (const char c : QByteArray("note")) QTest::keyClick(win_, c);
        QTRY_VERIFY(!item("mod-alpha"));
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(item("notes") && !item("modMenu"));
        QTRY_VERIFY(findView());  // 不需要键盘的面板不影响终端
        QTRY_VERIFY(item("button-notes"));
        shot("toolbar");
        for (const char* name : {"alpha", "beta"}) {
            click("button-more");
            QTRY_VERIFY(item(QStringLiteral("mod-") + name));
            click(QStringLiteral("mod-") + name);
            QTRY_VERIFY(item(name) && item(QStringLiteral("button-") + name));
        }
        const double x = place("button-alpha");
        click("button-notes");
        QTRY_VERIFY(!item("notes"));
        click("button-notes");
        QTRY_VERIFY(item("notes"));
        click("button-more");
        QTRY_VERIFY(item("mod-gamma"));
        click("mod-gamma");  // 替换最久没有用的 alpha，其余的按钮不动
        QTRY_VERIFY(item("button-gamma"));
        QCOMPARE(place("button-gamma"), x);
        // alpha 的面板还开着，因此临时显示在最左边，关闭后消失
        QVERIFY(item("button-alpha") && place("button-alpha") < place("button-notes"));
        click("button-alpha");
        QTRY_VERIFY(!item("alpha") && !item("button-alpha"));
        for (const char* name : {"notes", "alpha", "beta", "gamma"}) {
            QVERIFY(QDir(config() + "/mods/" + name).removeRecursively());
            QTRY_VERIFY(!item(QStringLiteral("button-") + name));
        }
        QTRY_VERIFY(findView());
        for (int n = 3; n > 0; --n) {  // mod 已经卸载，留下的空面板可以关闭
            QTRY_COMPARE(workspaces_->current()->panels()->count(), n + 1);
            CerdrApi::of(engine_.get())->link()->request(
                "panel.close", {{"panel", static_cast<PanelInfo*>(workspaces_->current()->panels()->items()[1])->id()}}, nullptr);
            QTRY_COMPARE(workspaces_->current()->panels()->count(), n);
        }

        // 用户改快捷键，保存后立即生效
        write("functions/x/nobody.json", "{ \"id\": \"x/nobody\", \"version\": 1, \"title\": \"没人会做\", \"description\": \"没有 mod 提供\","
                                         " \"input\": { \"file\": { \"type\": \"path\", \"required\": true } } }");
        write("triggers.json", "[{ \"on\": \"key:ctrl+shift+y\", \"call\": \"workspace.create\","
                               " \"input\": { \"command\": \"echo from-key; cat\", \"folder\": \"$pane.repo\" } },\n"
                               " { \"on\": \"key:ctrl+shift+u\", \"call\": \"x/nobody\", \"input\": { \"file\": \"$pane.repo\" } }]");
        QTRY_VERIFY(std::ranges::any_of(CerdrApi::of(engine_.get())->catalog()->triggers(),
                                        [](const QJsonObject& t) { return t["on"] == "key:ctrl+shift+y"; }));
        const QVariantMap keys = CerdrApi::of(engine_.get())->shortcuts();
        QCOMPARE(keys["workspace.create"].toString(), "Ctrl+Shift+Y");  // 显示的是用户改过的
        QCOMPARE(keys["workspace.next"].toString(), "Ctrl+Shift+Down");
        QTest::keyClick(win_, Qt::Key_U, kCtrlShift);
        QCOMPARE(problem(), "当前目录不在 git 仓库中");  // /usr/share
        type("cd " + QStringLiteral(CERDR_EXAMPLES));
        QTRY_VERIFY(info(shell)->repo() == QFileInfo(CERDR_EXAMPLES).path());
        QTest::keyClick(win_, Qt::Key_U, kCtrlShift);
        QVERIFY2(problem().contains("还没有安装能“没人会做”的 mod，可以在设置中安装"), qPrintable(problem()));
        QTest::keyClick(win_, Qt::Key_Y, kCtrlShift);
        QTRY_VERIFY(current() != shell && findView());
        QTRY_VERIFY(shows("from-key"));
        QCOMPARE(info(current())->cwd(), QFileInfo(CERDR_EXAMPLES).path());
        workspaces_->closeNow(workspaces_->current());
        QTRY_VERIFY(current() == shell && findView());
        QVERIFY(QFile::remove(config() + "/triggers.json"));
    }

    // 不在新建菜单中的 mod，从“更多…”中找到并新建以它为主体的工作区
    void moreMods() {
        const QString shell = current();
        for (int i = 10; i < 50; ++i)
            installMod(QStringLiteral("many-%1").arg(i), "\"area\": \"right\"",
                       QStringLiteral("Panel { objectName: \"many-%1\" }\n").arg(i));
        installMod("shared", "\"scope\": \"window\"", "Panel {}\n");
        QTRY_COMPARE(CerdrApi::of(engine_.get())->mods().size(), 40 + kBundled + 1);  // 还有 shared
        QTRY_VERIFY(findView());
        const auto inside = [&](const QString& name) {  // 在窗口之内，没有被截掉
            const QPoint p = middle(name);
            return p.y() > 0 && p.y() < win_->height();
        };

        QTest::keyClick(win_, Qt::Key_N, kCtrlShift);
        QTRY_VERIFY(item("newWorkspace") && !view_->hasActiveFocus());
        QTRY_COMPARE(items("program").size(), 2);  // 终端、更多…
        QTest::keyClick(win_, Qt::Key_Up);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(item("newFilter")->hasActiveFocus());
        QTest::keyClick(win_, Qt::Key_Up);  // 转到最后一项，列表随之滚动
        QTRY_VERIFY(inside("new-terminal"));
        QVERIFY(item("new-many-49") && !item("new-shared"));  // 整个窗口共用的不能作为主体
        shot("new-more");
        for (const char c : QByteArray("many-37")) QTest::keyClick(win_, c);
        QTRY_VERIFY(item("new-many-37") && !item("new-terminal"));
        QTest::keyClick(win_, Qt::Key_Escape);  // 先回到菜单，再打开时重新开始
        QTRY_COMPARE(items("program").size(), 2);
        QTRY_VERIFY(!item("newFilter")->isVisible() && !item("newFilter")->hasActiveFocus());
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(item("newFilter")->hasActiveFocus() && textOf("newFilter").isEmpty());
        for (const char c : QByteArray("many-37")) QTest::keyClick(win_, c);
        QTest::keyClick(win_, Qt::Key_Tab);  // 同样可以换目录
        QTRY_VERIFY(item("folder")->hasActiveFocus());
        item("folder")->setProperty("text", "/usr");
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(!item("newWorkspace") && current() != shell && item("many-37"));
        QCOMPARE(workspace(current())->folder(), "/usr");
        QCOMPARE(workspace(current())->terminals().size(), 0);
        workspaces_->closeNow(workspaces_->current());
        QTRY_VERIFY(current() == shell && findView());

        // 从这里选终端，与菜单中的终端相同
        QTest::keyClick(win_, Qt::Key_N, kCtrlShift);
        QTRY_VERIFY(item("newWorkspace") && !view_->hasActiveFocus());
        QMetaObject::invokeMethod(item("newWorkspace"), "showMore", QVariant(true));
        QTRY_VERIFY(item("newFilter")->hasActiveFocus());
        for (const char c : QByteArray("terminal")) QTest::keyClick(win_, c);
        QTRY_VERIFY(item("new-terminal"));
        click("new-terminal");
        QTRY_VERIFY(!item("newWorkspace") && current() != shell && findView());
        QTRY_VERIFY(shows("$"));
        workspaces_->closeNow(workspaces_->current());
        QTRY_VERIFY(current() == shell && findView());

        // 工具栏的菜单同样可以滚动
        QTest::keyClick(win_, Qt::Key_P, kCtrlShift);
        QTRY_VERIFY(item("modFilter") && item("modFilter")->hasActiveFocus());
        for (qsizetype i = CerdrApi::of(engine_.get())->mods().size(); i > 1; --i) QTest::keyClick(win_, Qt::Key_Down);
        QTRY_VERIFY(inside("mod-terminal"));
        shot("mod-menu-many");
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("modMenu") && findView());
        for (const QString& id : QDir(config() + "/mods").entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            QVERIFY(QDir(config() + "/mods/" + id).removeRecursively());
        QTRY_COMPARE(CerdrApi::of(engine_.get())->mods().size(), kBundled);
    }

    // 独立的阅读器，与别人写的 mod 相同：自己的功能和触发规则，新建工作区时以它为主体，位置在重新打开窗口以后还在
    void readerMod() {
        const QString shell = current(), folder = QFileInfo(dir_.path()).canonicalFilePath() + "/reader";
        write("../reader/a.demo", "a\n");
        write("../reader/b.demo", "b\n");
        write("../reader/c.txt", "c\n");
        if (!problem().isEmpty()) click("notice");  // 前一个测试留下的，点一下就关闭
        QCOMPARE(problem(), QString());
        write("mods/reader/functions/demo.view.json", R"({ "id": "demo.view", "version": 1, "title": "查看示例", "description": "查看", "input": { "file": { "type": "path", "required": true } } })");
        write("mods/reader/triggers.json", R"([{ "on": "click.path", "match": "*.demo", "call": "demo.view", "input": { "file": "$path" } }])");
        installMod("reader", "\"area\": \"right\", \"provides\": [\"demo.view\"]",
                   "Panel {\n  id: root\n  objectName: \"reader\"\n  property string file\n  property int page: 1\n  title: file.split('/').pop()\n  focusItem: keys\n"
                   "  Component.onCompleted: { if (savedState) { file = savedState.file; page = savedState.page } else if (input.file) file = input.file }\n"
                   "  onInputChanged: if (input.file) file = input.file\n"
                   "  onPageChanged: savedState = { file, page }\n"
                   "  Item { id: keys; focus: true; Keys.onPressed: e => { if (e.key === Qt.Key_PageDown) ++root.page } }\n}\n");
        write("settings.json", "{ \"newMenu\": [{ \"title\": \"终端\" }, { \"title\": \"阅读\", \"mod\": \"reader\" }] }");
        QTRY_COMPARE(CerdrApi::of(engine_.get())->settings()["newMenu"].toList().size(), 2);
        QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod("reader"));
        QTRY_VERIFY(findView());
        QTest::keyClick(win_, Qt::Key_N, kCtrlShift);
        QTRY_VERIFY(item("newWorkspace") && !view_->hasActiveFocus());
        shot("new-reader");
        QTest::keyClick(win_, Qt::Key_2);
        QTRY_VERIFY(current() != shell && item("reader"));
        QVERIFY2(problem().isEmpty(), qPrintable(problem()));
        const QString reader = current();
        QCOMPARE(workspace(reader)->terminals().size(), 0);
        QCOMPARE(workspace(reader)->label(), "reader");
        item("reader")->setProperty("file", folder + "/a.demo");
        QTRY_COMPARE(workspace(reader)->label(), "a.demo");
        QTRY_VERIFY(item("reader")->hasActiveFocus());
        for (int i = 2; i <= 3; ++i) {
            QTest::keyClick(win_, Qt::Key_PageDown);
            QTRY_COMPARE(item("reader")->property("page").toInt(), i);
        }
        QTest::qWait(600);  // 等它保存位置
        engine_.reset();
        openWindowAt(reader);
        QTRY_VERIFY(item("reader"));
        QCOMPARE(item("reader")->property("page").toInt(), 3);
        QCOMPARE(item("reader")->property("file").toString(), folder + "/a.demo");

        // 在终端里按住 Ctrl 点击文件名和网址
        workspace(shell)->select();
        QTRY_VERIFY(findView());
        type("cd " + folder + " && clear && echo b.demo https://example.com/a c.txt");
        QTRY_COMPARE(info(shell)->cwd(), folder);
        QTRY_VERIFY(view_->plainText().startsWith("b.demo https://example.com/a"));
        clickLink(3, 0);
        QTRY_VERIFY(workspaces_->current()->panels()->count() == 2);
        QTRY_VERIFY(std::ranges::any_of(items("reader"), [&](QQuickItem* i) { return i->isVisible() && i->property("file") == folder + "/b.demo"; }));
        QDesktopServices::setUrlHandler("https", this, "openedUrl");
        clickLink(15, 0);
        QTRY_COMPARE(opened_, QUrl("https://example.com/a"));
        // 没有从菜单打开过，但已经显示，因此工具栏上有按钮，按一下关闭
        QTRY_VERIFY(item("button-reader"));
        click("button-reader");
        QTRY_COMPARE(workspaces_->current()->panels()->count(), 1);
        QTRY_VERIFY(!item("button-reader"));
        QTRY_VERIFY(textOf("buttonHint") != "reader");  // 按钮的提示也一起消失
        // 没有装编辑器，因此代码文件不能点；用快捷键打开文件时，提示在哪里安装
        QTRY_VERIFY(findView());
        QTest::mouseMove(win_, view_->mapToScene(view_->cellRect(31, 0).center()).toPoint());
        QTest::qWait(300);
        QVERIFY(!underlined(view_, 31, 0));
        press("Ctrl+Shift+O");
        QTRY_COMPARE(problem(), "还没有安装能“按名称打开文件”的 mod，可以在设置中安装");
        click("notice");
        QTRY_COMPARE(problem(), QString());

        // 折成几行的网址，点击其中任何一行都是完整的
        const QString longUrl = "https://example.com/" + QString(view_->columns() * 2, 'b');
        QTRY_VERIFY(findView());
        type("clear && echo " + longUrl);
        QTRY_VERIFY(view_->plainText().startsWith("https://example.com/bbb"));
        opened_.clear();
        clickLink(5, 1);
        QTRY_COMPARE(opened_.toString(), longUrl);
        QDesktopServices::unsetUrlHandler("https");
        workspaces_->closeNow(workspace(reader));
        QTRY_COMPARE(order(), QStringList{shell});
        QTRY_VERIFY(findView());
        write("settings.json", "{}");  // 菜单中不再提到它
        QTRY_VERIFY(CerdrApi::of(engine_.get())->settings()["newMenu"].toList().size() != 2);
        uninstall("reader");
        QCOMPARE(problem(), QString());
    }

    // 没有响应的 mod：中断它，一再发生时不再使用，其它部分照常
    void stuckMod() {
        Watchdog* dog = CerdrApi::of(engine_.get())->watchdog();
        const QString shell = current(), spin = "while (true) {}";
        int version = 0;
        const auto open = [&](const QString& qml, bool loads = true) {
            const QString text = QStringLiteral("version-%1").arg(++version);
            installMod("stuck", "\"provides\": []", "Panel { id: root\n Text { objectName: \"stuckText\"; text: \"" + text + "\" }\n" + qml + "\n}\n");
            if (version == 1) {
                QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod("stuck"));
                CerdrApi::of(engine_.get())->open("stuck");
            }
            if (loads) QTRY_COMPARE(textOf("stuckText"), text);
        };
        const auto works = [&](const QString& word) {
            view_->forceActiveFocus();
            type("echo " + word);
            QTRY_VERIFY(shows("\n" + word));
        };
        const auto stopped = [&] { return problem().contains("“stuck”一直没有响应"); };
        const auto retired = [&] { return problem().contains("“stuck”一再没有响应") && !item("stuckText"); };

        // 点击以后死循环，两秒后中断。try 不能挡住中断
        open("TapHandler { onTapped: { while (true) { try { " + spin + " } catch (e) {} } } }");
        const QPoint at = middle("stuckText");
        const std::clock_t from = std::clock();  // 按占用处理器的时间计算，电脑很忙时钟表时间更长
        QTest::mouseClick(win_, Qt::LeftButton, {}, at);
        const double used = double(std::clock() - from) / CLOCKS_PER_SEC;
        QVERIFY2(used >= 1.9 && used < 3, qPrintable(QString::number(used)));
        QTRY_VERIFY2(stopped(), qPrintable(problem()));
        QVERIFY(item("stuckText"));  // 第一次只是中断
        works("after-first");
        QTest::mouseClick(win_, Qt::LeftButton, {}, at);
        QTRY_VERIFY2(retired(), qPrintable(problem()));
        shot("mod-stuck");
        works("after-second");
        dog->setLimit(300);

        // 修改文件后重新加载。各种运行代码的方式都能找到是谁
        const char* ways[] = {
            "Timer { interval: 1; running: true; onTriggered: { while (true) {} } }",
            "MouseArea { anchors.fill: parent; onClicked: { while (true) {} } }",
            "focusItem: keys\n Item { id: keys; Keys.onPressed: { while (true) {} } }",
            "Component.onCompleted: Qt.callLater(() => root.exec({ argv: [\"true\"] }, r => { while (true) {} }))",
            "onInputChanged: { while (true) {} }",
        };
        for (const char* way : ways) {
            const QByteArray w = way;
            open(way);
            if (w.contains("MouseArea")) QTest::mouseClick(win_, Qt::LeftButton, {}, middle("stuckText"));
            if (w.contains("Keys")) {
                qobject_cast<Panel*>(item("stuckText")->parentItem())->focusItem()->forceActiveFocus();
                QVERIFY(!view_->hasActiveFocus());
                QTest::keyClick(win_, Qt::Key_A);
            }
            if (w.contains("onInput")) openPanel({{"mod", "stuck"}, {"input", QJsonObject{{"a", 1}}}});
            QTRY_VERIFY2(stopped(), way);
            QVERIFY(item("stuckText"));
            works("alive");
        }

        // 打开时就不能结束，与有错误相同
        open("Component.onCompleted: { while (true) {} }", false);
        QTRY_VERIFY2(problem().contains("“stuck”有错误：打开时一直没有响应"), qPrintable(problem()));
        works("after-load");

        // 几个 mod 都响应同一个变化时不知道是谁。自带的不受影响，它最多两次以后停用
        open("Connections { target: Cerdr.workspaces; function onCountChanged() { while (true) {} } }");
        run("cat");
        QTRY_VERIFY2(problem().contains("有 mod 一直没有响应"), qPrintable(problem()));
        QTRY_VERIFY(item("row-" + shell) && item("row-" + shell)->height() > 0 && item("row-" + current()) && item("row-" + current())->height() > 0);
        shot("mod-stuck-list");
        CerdrApi::of(engine_.get())->link()->request("workspace.close", {{"workspace", current()}}, nullptr);
        QTRY_VERIFY2(problem().contains("“stuck”一再没有响应"), qPrintable(problem()));
        QTRY_COMPARE(current(), shell);
        QTRY_VERIFY(findView());
        works("after-all");

        // 占用时间长但能结束的不受影响，等待时间也不算
        dog->setLimit(2000);
        open("property int n: 0\n TapHandler { onTapped: { const end = Date.now() + 700; while (Date.now() < end) {} root.n = 1 } }");
        QTest::mouseClick(win_, Qt::LeftButton, {}, middle("stuckText"));
        QCOMPARE(item("stuckText")->parentItem()->property("n").toInt(), 1);
        uninstall("stuck");
        QCOMPARE(problem(), QString());
    }

    // 带有 C++ 部分的示例：编译之前、编译以后、由更新的 Qt 编译、更新以后
    void pluginMod() {
        const QString shell = current(), code = QFileInfo(dir_.path()).canonicalFilePath() + "/sample.cpp";
        const QString built = QStringLiteral(CERDR_PLUGINS "/code-view/CodeView"), plugin = config() + "/mods/code-view/CodeView";
        QFile f(code);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("/* 说明\n   第二行 */\n#include <string>\n");
        for (int i = 4; i <= 200; ++i) f.write("int value" + QByteArray::number(i) + " = 42;  // 注释\n");
        f.close();
        copyTree(QStringLiteral(CERDR_EXAMPLES "/mods/code-view"), "mods/code-view");
        QDir(plugin).removeRecursively();  // 开发时可能在源码目录中编译过
        QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod("code-view"));
        CerdrApi::of(engine_.get())->call("code.view", {{"file", code}, {"line", 120}});
        QTRY_VERIFY2(problem().contains("C++ 部分还没有编译"), qPrintable(problem()));

        // 使用更新的 Qt 编译的，由 Qt 拒绝加载。修改动态库中记录的版本来模拟
        copyTree(built, "mods/code-view/CodeView");
        const QString library = plugin + "/libcode_view.so";
        QFile so(library);
        QVERIFY(so.open(QIODevice::ReadOnly));
        const QByteArray good = so.readAll();
        so.close();
        QByteArray bad = good;
        const qsizetype at = bad.indexOf(QByteArrayLiteral("qt-project!\0")) + 12;
        QCOMPARE(bad[at + 1], char(QT_VERSION_MAJOR));
        bad[at + 2] = char(QT_VERSION_MINOR + 1);
        const auto replace = [&](const QByteArray& content) {
            // 写好以后再换过去：机器很忙时，后台会读到写了一半的，写完以后又当成更新了一次
            QFile out(plugin + "/.new");
            QVERIFY(out.open(QIODevice::WriteOnly) && out.write(content) == content.size());
            out.close();
            QCOMPARE(std::rename(qPrintable(out.fileName()), qPrintable(library)), 0);
        };
        replace(bad);
        QTRY_VERIFY2(problem().contains("需要重新编译"), qPrintable(problem()));
        shot("plugin-incompatible");

        replace(good);
        QTRY_VERIFY2(item("code"), qPrintable(problem()));
        QTRY_VERIFY(textOf("code").contains("value200"));
        QCOMPARE(problem(), QString());
        // 定位到第 120 行，关键字和注释有不同的颜色
        QTRY_VERIFY(item("codeView")->property("title") == "sample.cpp");
        const auto close = [](const QColor& a, const QColor& b) {  // 显卡绘制的细笔画没有完全相同的颜色
            return std::abs(a.red() - b.red()) <= 30 && std::abs(a.green() - b.green()) <= 30 && std::abs(a.blue() - b.blue()) <= 30;
        };
        int keywords = 0, comments = 0;
        const auto coloured = [&] {  // 刚打开时可能还没有排好
            const QImage image = screenshot();
            const QRect area = item("codeView")->mapRectToScene(item("codeView")->boundingRect()).toRect() & image.rect();
            keywords = comments = 0;
            for (int y = area.top(); y < area.bottom(); ++y)
                for (int x = area.left(); x < area.right(); ++x) {
                    keywords += close(image.pixelColor(x, y), QColor("#c792ea"));
                    comments += close(image.pixelColor(x, y), QColor("#f0a868"));
                }
            return keywords > 20 && comments > 20;
        };
        QTRY_VERIFY2(coloured(), qPrintable(QStringLiteral("%1 %2").arg(keywords).arg(comments)));
        shot("plugin");

        // 用户在终端里时，它重新加载、再次载入文件，也不拿走键盘
        view_->forceActiveFocus();
        QPointer<QQuickItem> old = item("codeView");
        QFile again(config() + "/mods/code-view/Main.qml");
        QVERIFY(again.open(QIODevice::Append) && again.write("\n") == 1);
        again.close();
        QTRY_VERIFY(!old && item("code") && textOf("code").contains("value200"));
        QTest::qWait(100);
        QVERIFY2(view_->hasActiveFocus(), qPrintable(focused()));

        // 按住 Ctrl 点击终端里的文件名和行号
        type("cd " + QFileInfo(code).path() + " && clear && echo sample.cpp:7");
        QTRY_COMPARE(info(shell)->cwd(), QFileInfo(code).path());
        QTRY_VERIFY2(view_->plainText().startsWith("sample.cpp:7"), qPrintable(focused() + "\n" + view_->plainText().trimmed()));
        clickLink(3, 0);
        QTRY_COMPARE(textOf("code").left(item("code")->property("cursorPosition").toInt()).count('\n'), 6);
        QCOMPARE(problem(), QString());

        // 只改 QML 时立即生效；C++ 部分更新后提示重新打开窗口
        QFile main(config() + "/mods/code-view/Main.qml");
        QVERIFY(main.open(QIODevice::ReadWrite));
        const QByteArray text = main.readAll();
        main.resize(0);
        main.seek(0);
        main.write(QByteArray(text).replace("objectName: \"codeView\"", "objectName: \"codeViewNew\""));
        main.close();
        QTRY_VERIFY(item("codeViewNew"));
        QCOMPARE(problem(), QString());
        replace(good);
        QTRY_VERIFY2(problem().contains("C++ 部分有更新，重新打开窗口后生效"), qPrintable(problem()));
        QVERIFY(item("codeViewNew"));

        uninstall("code-view");
        QCOMPARE(current(), shell);
    }

    // 每次都使窗口崩溃的 mod：最多意外退出两次，之后停用它，窗口正常打开，终端一直在运行
    void crashingMod() {
        const QString shell = current();
        write("functions/x/crash.json", "{ \"id\": \"x/crash\", \"version\": 1, \"title\": \"崩溃\", \"description\": \"使窗口崩溃\","
                                        " \"input\": { \"file\": { \"type\": \"path\" } }, \"output\": { \"done\": { \"type\": \"bool\" } } }");
        type("echo $((40 + 2))");
        QTRY_VERIFY(shows("\n42"));
        engine_.reset();
        const auto install = [&](int after) {
            installMod("crash-mod", "\"plugin\": \"CrashMod\", \"provides\": [\"x/crash\"]",
                       QStringLiteral("import CrashMod\nPanel { Crash { after: %1 } }\n").arg(after));
            copyTree(QStringLiteral(CERDR_PLUGINS "/crash-mod/CrashMod"), "mods/crash-mod/CrashMod");
        };
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("QT_QPA_PLATFORM", "offscreen");
        // 返回是否意外退出。没有退出时说明正常打开了，由这里结束它
        const auto crashes = [&] {
            QProcess p;
            p.setProcessEnvironment(env);
            p.start(QCoreApplication::applicationDirPath() + "/cerdr-window", QStringList());
            if (p.waitForFinished(2500)) return p.exitStatus() == QProcess::CrashExit;
            p.terminate();
            p.waitForFinished();
            return false;
        };
        // 正常关闭窗口不算，即使刚刚打开
        installMod("fine", "\"provides\": []", "Panel { Text { objectName: \"fine\"; text: \"ok\" } }\n");
        for (int i = 0; i < 3; ++i) {
            openWindow();
            QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod("fine"));
            if (i == 0) CerdrApi::of(engine_.get())->open("fine");
            QTRY_VERIFY2(textOf("fine") == "ok", qPrintable(problem()));
            if (i < 2) engine_.reset();
        }
        uninstall("fine");
        engine_.reset();
        // 正在加载时，以及加载以后不久
        for (const int after : {-1, 200}) {
            install(after);
            openWindow();
            QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod("crash-mod"));
            // 不在测试的进程中显示它：先由后台放进工作区，然后立即关闭窗口
            CerdrApi::of(engine_.get())->link()->send({{"t", "req"}, {"id", 100000}, {"m", "panel.open"}, {"p", QJsonObject{{"mod", "crash-mod"}, {"workspace", current()}}}});
            engine_.reset();
            QVERIFY(crashes());
            QVERIFY(crashes());
            QVERIFY(!crashes());
            openWindow();
            QTRY_VERIFY2(problem().contains("“crash-mod”后窗口连续两次意外退出"), qPrintable(problem()));
            QCOMPARE(current(), shell);
            QTRY_VERIFY(findView());
            QTRY_VERIFY(shows("\n42"));
            const int number = 1000 + after;
            type(QStringLiteral("echo $((%1 + 1))").arg(number - 1));
            QTRY_VERIFY(shows("\n" + QString::number(number)));
            QTRY_VERIFY(inBar("crash-mod", "barTitle") && inBar("crash-mod", "barTitle")->property("text") == "crash-mod");
            shot("mod-crashed");
            // agent 要用它时立即得到失败的结果，不会一直等
            ServerLink* link = CerdrApi::of(engine_.get())->link();
            QString status;
            link->request("call.start", {{"function", "x/crash"}, {"input", QJsonObject{{"file", "/a"}}}, {"workspace", current()}},
                          [&](const QJsonObject& ok, const QString& error) {
                              if (!error.isEmpty()) status = error;
                              else link->request("call.wait", {{"call", ok["call"]}}, [&](const QJsonObject& r, const QString&) {
                                  status = r["status"].toString() + r["message"].toString();
                              });
                          });
            QTRY_VERIFY2(status.contains("意外退出"), qPrintable(status));
            uninstall("crash-mod");
            engine_.reset();
        }
        openWindow();
    }

    void onlyPublicInterface() {
        const QString dir = QCoreApplication::applicationDirPath() + "/../share/cerdr/mods";
        QDirIterator files(dir, {"*.qml", "*.mjs", "*.js"}, QDir::Files, QDirIterator::Subdirectories);
        int n = 0;
        while (files.hasNext()) {
            QFile f(files.next());
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QStringList lines = QString::fromUtf8(f.readAll()).split('\n');
            for (const QString& line : lines)
                if (line.startsWith("import ")) {
                    const QString what = line.section(' ', 1, 1);
                    QVERIFY2(what == "Cerdr" || what.startsWith("Qt") || what.startsWith('"'),
                             qPrintable(f.fileName() + "：" + line));
                }
            ++n;
        }
        QVERIFY(n >= 3);
    }
};

CERDR_TEST_MAIN(ModsTest)
#include "mods_test.moc"
