// mod：加载和替换、layout、工具栏、触发规则、示例。
#include <QDesktopServices>
#include <QDirIterator>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>

#include "window_test.h"

class ModsTest : public WindowTest {
    Q_OBJECT
    QUrl opened_;  // 最近一次交给浏览器的网址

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
        installMod("my-notes", "\"placement\": \"right\"",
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

        workspaces_->select(workspace(shell));
        QTRY_VERIFY(findView());
        QCOMPARE(textOf("notes"), QString());
        workspaces_->select(workspace(agent));
        QTRY_VERIFY(item("notes")->hasActiveFocus());  // 焦点也与离开时一致
        QCOMPARE(textOf("notes"), "draft");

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
        engine_.reset();
        installMod("first", fields, "Panel { oops: 1 }\n");
        openWindow();
        QTRY_COMPARE(textOf("second"), "empty");
        QTRY_VERIFY2(problem().contains("“first”有错误") && problem().contains("oops"), qPrintable(problem()));
        QVERIFY(workspaces_->current()->openMods().contains("second") && !workspaces_->current()->openMods().contains("first"));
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
        QTRY_COMPARE(CerdrApi::of(engine_.get())->mods().size(), 2);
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
            installMod(name, "\"placement\": \"right\"",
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
        write("triggers.json", "[{ \"on\": \"key:ctrl+shift+y\", \"call\": \"workspace.create\","
                               " \"input\": { \"command\": \"echo from-key; cat\", \"folder\": \"$pane.repo\" } },\n"
                               " { \"on\": \"key:ctrl+shift+u\", \"call\": \"text.edit\", \"input\": { \"file\": \"$pane.repo\" } }]");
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
        QVERIFY2(problem().contains("还没有安装能“编辑文本文件”的 mod"), qPrintable(problem()));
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
            installMod(QStringLiteral("many-%1").arg(i), "\"placement\": \"right\"",
                       QStringLiteral("Panel { objectName: \"many-%1\" }\n").arg(i));
        installMod("shared", "\"scope\": \"window\"", "Panel {}\n");
        QTRY_COMPARE(CerdrApi::of(engine_.get())->mods().size(), 43);  // 还有终端、审阅和 shared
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
        QTRY_COMPARE(CerdrApi::of(engine_.get())->mods().size(), 2);
    }

    // 用 PDF 阅读器验收：从新建菜单打开，没有终端；重新打开窗口后还在原来那一页；点击终端里的文件名打开
    void pdfReader() {
        const QString shell = current(), file = QFileInfo(dir_.path()).canonicalFilePath() + "/说明 1.pdf";
        const QString other = QFileInfo(dir_.path()).canonicalFilePath() + "/other.pdf";
        for (const QString& f : {file, other}) {
            QPdfWriter pdf(f);
            pdf.setPageSize(QPageSize(QPageSize::A5));
            QPainter p(&pdf);
            p.setFont(QFont("Noto Sans CJK SC", 40));
            for (int i = 1; i <= 5; ++i) {
                if (i > 1) pdf.newPage();
                p.drawText(QRect(0, 0, pdf.width(), pdf.height()), Qt::AlignCenter, QStringLiteral("第 %1 页").arg(i));
            }
        }
        const QString from = QStringLiteral(CERDR_EXAMPLES "/mods/pdf-reader");
        for (QDirIterator all(from, QDir::Files, QDirIterator::Subdirectories); all.hasNext();) {
            QFile f(all.next());
            QVERIFY(f.open(QIODevice::ReadOnly));
            write("mods/pdf-reader" + f.fileName().mid(from.size()), QString::fromUtf8(f.readAll()));
        }
        write("settings.json", "{ \"newMenu\": [{ \"title\": \"终端\" }, { \"title\": \"PDF\", \"mod\": \"pdf-reader\" }] }");
        QTRY_COMPARE(CerdrApi::of(engine_.get())->settings()["newMenu"].toList().size(), 2);
        QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod("pdf-reader"));
        QTRY_VERIFY(findView());
        QTest::keyClick(win_, Qt::Key_N, kCtrlShift);
        QTRY_VERIFY(item("newWorkspace") && !view_->hasActiveFocus());
        shot("new-pdf");
        QTest::keyClick(win_, Qt::Key_2);
        QTRY_VERIFY(current() != shell && item("pdfReader"));
        QVERIFY2(problem().isEmpty(), qPrintable(problem()));
        const QString reader = current();
        QCOMPARE(workspace(reader)->terminals().size(), 0);
        QCOMPARE(workspace(reader)->label(), "PDF");

        QMetaObject::invokeMethod(item("pdfReader"), "openFile", QVariant(file), QVariant(1));
        QTRY_COMPARE(item("pdfReader")->property("pages").toInt(), 5);
        QTRY_COMPARE(workspace(reader)->label(), "说明 1.pdf");
        QTRY_COMPARE(item("pdfReader")->property("wanted").toInt(), 0);
        const auto page = [&] { return item("pdfReader") ? item("pdfReader")->property("page").toInt() : -1; };
        // 画面上方实际是哪一页，不只看显示的页码
        const auto shownPage = [&] {
            QPoint cell(-1, -1);
            for (QQuickItem* i : allItems(item("pdfReader")))
                if (i->inherits("QQuickTableView"))
                    QMetaObject::invokeMethod(i, "cellAtPos", Q_RETURN_ARG(QPoint, cell),
                                              Q_ARG(QPointF, QPointF(i->width() / 2, 60)), Q_ARG(bool, true));
            return cell.y() + 1;
        };
        for (int i = 2; i <= 3; ++i) {
            QTest::keyClick(win_, Qt::Key_PageDown);
            QTRY_COMPARE(page(), i);
            QTRY_COMPARE(shownPage(), i);
        }
        QTest::qWait(600);  // 等画面完成，并保存位置
        shot("pdf");
        engine_.reset();
        openWindowAt(reader);
        QTRY_COMPARE(page(), 3);
        QTRY_COMPARE(shownPage(), 3);
        QTest::qWait(300);
        QCOMPARE(page(), 3);
        QCOMPARE(shownPage(), 3);

        // 在终端里按住 Ctrl 点击文件名和网址
        workspaces_->select(workspace(shell));
        QTRY_VERIFY(findView());
        type("cd " + QFileInfo(other).path() + " && clear && echo other.pdf https://example.com/a");
        QTRY_COMPARE(info(shell)->cwd(), QFileInfo(other).path());
        QTRY_VERIFY(view_->plainText().startsWith("other.pdf https://example.com/a"));
        QTest::mouseClick(win_, Qt::LeftButton, Qt::ControlModifier, view_->mapToScene(view_->cellRect(3, 0).center()).toPoint());
        QTRY_VERIFY(workspaces_->current()->panels()->count() == 2);
        QTRY_VERIFY(std::ranges::any_of(items("pdfReader"), [&](QQuickItem* i) {
            return i->isVisible() && i->property("file") == other && i->property("pages") == 5; }));
        QTest::qWait(300);
        const auto beside = [&]() -> QQuickItem* {
            for (QQuickItem* i : items("pdfReader"))
                if (i->isVisible()) return i;
            return nullptr;
        };
        // 显示出来的每一页，左右都在面板之内
        const auto inside = [&] {
            const QQuickItem* const reader = beside();
            int shown = 0;
            for (const QQuickItem* c : allItems(beside())) {
                if ((!c->inherits("QQuickPdfPageImage") && !c->inherits("QQuickImage")) || c->height() < 200) continue;
                const QRectF r = c->mapRectToItem(reader, c->boundingRect());
                if (r.bottom() < 0 || r.top() > reader->height()) continue;  // 看不到的，或者留着备用的
                if (r.left() < 0 || r.right() > reader->width()) return 0;
                ++shown;
            }
            return shown;
        };
        QVERIFY(inside() > 0);
        shot("pdf-beside");
        for (int i = 2; i <= 3; ++i) QMetaObject::invokeMethod(beside(), "move", Q_ARG(QVariant, 1));
        QTRY_COMPARE(beside()->property("page").toInt(), 3);
        QTest::qWait(100);
        QVERIFY(inside() > 0);
        QDesktopServices::setUrlHandler("https", this, "openedUrl");
        QTest::mouseClick(win_, Qt::LeftButton, Qt::ControlModifier, view_->mapToScene(view_->cellRect(15, 0).center()).toPoint());
        QTRY_COMPARE(opened_, QUrl("https://example.com/a"));
        // 没有从菜单打开过，但已经显示，因此工具栏上有按钮，按一下关闭
        QTRY_VERIFY(item("button-pdf-reader"));
        click("button-pdf-reader");
        QTRY_COMPARE(workspaces_->current()->panels()->count(), 1);
        QTRY_VERIFY(!item("button-pdf-reader"));
        QTRY_VERIFY(textOf("buttonHint") != "PDF");  // 按钮的提示也一起消失

        // 折成几行的网址，点击其中任何一行都是完整的
        const QString longUrl = "https://example.com/" + QString(view_->columns() * 2, 'b');
        QTRY_VERIFY(findView());
        type("clear && echo " + longUrl);
        QTRY_VERIFY(view_->plainText().startsWith("https://example.com/bbb"));
        opened_.clear();
        QTest::mouseClick(win_, Qt::LeftButton, Qt::ControlModifier, view_->mapToScene(view_->cellRect(5, 1).center()).toPoint());
        QTRY_COMPARE(opened_.toString(), longUrl);
        QDesktopServices::unsetUrlHandler("https");
        workspaces_->closeNow(workspace(reader));
        QTRY_COMPARE(order(), QStringList{shell});
        QTRY_VERIFY(findView());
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
                    QVERIFY2(what == "Cerdr" || what.startsWith("QtQuick") || what.startsWith('"'),
                             qPrintable(f.fileName() + "：" + line));
                }
            ++n;
        }
        QVERIFY(n >= 3);
    }
};

QTEST_MAIN(ModsTest)
#include "mods_test.moc"
