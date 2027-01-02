// 终端：按键、输入法、画面、链接、关闭窗口后继续运行。
#include <QClipboard>
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QLocalServer>
#include <QLocalSocket>
#include <cmath>

#include "links.h"
#include "window_test.h"

class TerminalTest : public WindowTest {
    Q_OBJECT
    // 能打开文件的 mod。没有它时，文件的路径不显示为能点
    void installEditor() {
        installMod("opener", "\"provides\": [\"text.edit\"]", "Panel { }\n");
        QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod("opener"));
    }

    // 几个真的存在的文件，返回它们所在的目录
    QString makeFiles() {
        const QString folder = QFileInfo(dir_.path()).canonicalFilePath() + "/links";
        for (const char* name : {"src/a.cpp", "lib/z.h", "说明"}) {
            QFile f(folder + "/" + name);
            QDir().mkpath(QFileInfo(f).path());
            if (!f.open(QIODevice::WriteOnly)) qWarning("无法建立 %s", name);
        }
        return folder;
    }

private slots:
    void typing() {
        type("echo Hello-$((40+2))");
        QTRY_VERIFY(shows("Hello-42"));
        type("echo 'A!@#[]{}|~'");
        QTRY_VERIFY(shows("\nA!@#[]{}|~"));
        type("echo waiting; sleep 30");
        QTRY_VERIFY(shows("\nwaiting"));
        QTest::qWait(200);  // 等 sleep 真正开始运行
        QTest::keyClick(win_, Qt::Key_C, Qt::ControlModifier);
        type("echo stopped");
        QTRY_VERIFY(shows("\nstopped"));
    }

    void chineseInput() {
        QInputMethodEvent composing("nihao", {});
        QCoreApplication::sendEvent(view_, &composing);
        shot("preedit");
        QInputMethodEvent commit("", {});
        commit.setCommitString("echo 你好，世界");
        QCoreApplication::sendEvent(view_, &commit);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(shows("\n你好，世界"));
    }

    void selectAndCopy() {
        type("clear; echo select-me please");
        QTRY_VERIFY(shows("\nselect-me please") || view_->plainText().startsWith("select-me please"));
        const int y = int(view_->plainText().left(view_->plainText().lastIndexOf("select-me")).count('\n'));
        const auto at = [&](int x) { return view_->mapToScene(view_->cellRect(x, y).center()).toPoint(); };
        QTest::mousePress(win_, Qt::LeftButton, {}, at(0));
        QTest::mouseMove(win_, at(4));
        QTest::mouseMove(win_, at(8));
        QTest::mouseRelease(win_, Qt::LeftButton, {}, at(8));
        QGuiApplication::clipboard()->clear();
        QTest::keyClick(win_, Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(QGuiApplication::clipboard()->text(), "select-me");
        shot("select");
        QGuiApplication::clipboard()->setText("echo pasted-text");
        QTest::keyClick(win_, Qt::Key_V, Qt::ControlModifier | Qt::ShiftModifier);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(shows("\npasted-text"));
    }

    void scrollbar() {
        auto* bar = items("scrollbar", view_->parentItem()).value(0);
        QVERIFY(bar);
        type("clear");
        QTRY_VERIFY(!bar->isVisible());  // 没有历史输出
        type("clear; seq -f 'row %g' 1 5000");
        QTRY_VERIFY(shows("\nrow 5000"));
        auto* thumb = items("scrollthumb", view_->parentItem()).value(0);
        QTRY_VERIFY(bar->isVisible());
        QTest::mouseMove(win_, view_->mapToScene({200, 200}).toPoint());
        QTRY_VERIFY(!thumb->isVisible());  // 在底部
        const auto at = [&](qreal y) { return bar->mapToScene({bar->width() / 2, y}).toPoint(); };
        const auto middle = [&] { return thumb->y() + thumb->height() / 2; };
        QTest::mouseMove(win_, at(middle()));
        QTRY_VERIFY(thumb->isVisible());

        // 拖到最上面和中间，再拖回底部
        QTest::mousePress(win_, Qt::LeftButton, {}, at(middle()));
        for (const qreal y : {0.7, 0.4, 0.1}) QTest::mouseMove(win_, at(bar->height() * y));
        QTest::mouseMove(win_, at(-3));
        QTRY_COMPARE(view_->scrollPosition(), 0.0);
        QTRY_VERIFY(shows("row 1\nrow 2\n"));
        QTest::mouseMove(win_, at(bar->height() / 2));
        QTRY_VERIFY(shows("row 2500\n"));
        shot("scrollbar");
        QTest::mouseMove(win_, at(bar->height() + 3));
        QTRY_VERIFY(shows("\nrow 5000"));
        QTest::mouseRelease(win_, Qt::LeftButton, {}, at(bar->height() - 2));
        type("echo after-scrolling");
        QTRY_VERIFY(shows("\nafter-scrolling"));  // 回到底部以后继续跟随输出

        // 点在滚动条以外的地方
        QTest::mouseClick(win_, Qt::LeftButton, {}, at(bar->height() / 2));
        QTRY_VERIFY(shows("row 2500\n"));

        // 全屏程序没有历史输出，右边的格子也归它
        type("printf '\\033[?1049h'; echo full; sleep 1; printf '\\033[?1049l'");
        QTRY_VERIFY(shows("full") && !bar->isVisible());
        QTRY_VERIFY(bar->isVisible());
        QTest::qWait(200);  // 等提示符出现
        type("printf '\\033c'");  // 完全重置，见 CLAUDE.md“已知的坑”中用过全屏程序以后
        QTRY_VERIFY(!bar->isVisible());
    }

    void appearance() {
        type("clear; printf '\\033[1;31mbold red\\033[0m \\033[3;32mitalic\\033[0m \\033[7minverse\\033[0m "
             "\\033[4munder\\033[0m \\033[9mstrike\\033[0m \\033[2mfaint\\033[0m \\033[44m blue \\033[0m\\n'");
        QTRY_VERIFY(shows("faint  blue"));  // 等命令结束再输入，否则提前输入的字符会混入画面
        type("printf '\\342\\225\\255\\342\\224\\200\\342\\224\\200\\342\\224\\200\\342\\224\\200\\342\\225\\256\\n"
             "\\342\\224\\202\\344\\270\\255\\346\\226\\207\\342\\224\\202\\n"
             "\\342\\225\\260\\342\\224\\200\\342\\224\\200\\342\\224\\200\\342\\224\\200\\342\\225\\257\\n"
             "\\342\\226\\220\\342\\226\\233\\342\\226\\210\\342\\226\\210\\342\\226\\210\\342\\226\\234\\342\\226\\214\\n'");
        QTRY_VERIFY(shows("▐▛███▜▌"));
        QTRY_VERIFY(shows("│中文│"));
        QTest::qWait(100);
        shot("appearance");
        QVERIFY2(view_->plainText().startsWith("bold red"), qPrintable(view_->plainText()));
    }

    // 中文字体里的引号、圆点等有两格宽，而终端只给一格，不能画到旁边的字上；粗体不能糊成一团
    void glyphsStayInCells() {
        QFile f(dir_.path() + "/glyphs");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("“ ” ● … — → ★ ① ❤️ 😀 完\n\033[1m删除一项警告\033[0m\n删除一项警告\n“完成”●测试…\n"
                "a“a”a●a…a—a→a★a①a\n");
        f.close();
        type("clear; cat '" + f.fileName() + "'");
        QTRY_VERIFY(shows("a①a"));
        win_->setProperty("problem", "");
        QTest::qWait(100);
        const QImage image = shot("glyphs");
        const qreal scale = image.devicePixelRatio();
        // 一格中的墨迹：各个像素与背景的差别之和
        const auto ink = [&](int x, int y, int cells = 1) {
            const QRectF r = view_->mapRectToScene(QRectF(view_->cellRect(x, y)));
            const qreal width = r.width() * cells;
            const QColor back = image.pixelColor(view_->mapToScene(view_->cellRect(60, y).center()).toPoint() * scale);  // 同一行里没有字的地方
            double sum = 0;
            for (int py = int(r.top() * scale) + 1; py < int(r.bottom() * scale); ++py)
                for (int px = int(std::ceil(r.left() * scale)); px < int((r.left() + width) * scale); ++px)
                    sum += std::max(0, image.pixelColor(px, py).lightness() - back.lightness()) / 255.0;
            return sum;
        };
        const QString line = view_->plainText().section('\n', 4, 4);
        QVERIFY2(line.startsWith("a“a”a●a…a—a→a★a①a"), qPrintable(line));
        const double alone = ink(0, 4);
        for (int x = 1; x < 17; x += 2) {
            const QString what = QStringLiteral("“%1”：自己的格子 %2，后面的 a %3，应为 %4")
                                     .arg(line[x]).arg(ink(x, 4)).arg(ink(x + 1, 4)).arg(alone);
            QVERIFY2(ink(x, 4) > 1 && std::abs(ink(x + 1, 4) - alone) < alone * 0.05, qPrintable(what));
        }
        const double bold = ink(0, 1, 12), normal = ink(0, 2, 12);
        qInfo("粗体与普通字的墨迹之比 %.2f", bold / normal);
        QVERIFY2(bold > normal * 1.02 && bold < normal * 1.45, qPrintable(QString::number(bold / normal)));
    }

    void keepsRunningWithoutWindow() {
        type("clear; sleep 1; echo finished-while-closed");
        const QString term = view_->term();
        engine_.reset();
        QTest::qWait(1300);
        openWindow();
        QTRY_VERIFY(shows("\nfinished-while-closed") || view_->plainText().startsWith("finished-while-closed"));
        QCOMPARE(view_->term(), term);
    }

    // 重画的内容必须留在终端里，不能跑到窗口的其它位置
    void redrawnInPlace() {
        const auto pixel = [&](int x, int y) {
            const QPointF p = view_->mapToScene(view_->cellRect(x, y).topLeft()) * win_->devicePixelRatio();
            return screenshot().pixelColor(p.toPoint());
        };
        // 第一行有底色，第二行是提示符和光标
        type("clear; printf '\\033[48;2;10;200;30m   \\033[0m\\n'");
        QTRY_VERIFY(view_->plainText().trimmed() == "$");
        QTRY_COMPARE(pixel(1, 0), QColor(10, 200, 30));
        QTest::mouseDClick(win_, Qt::LeftButton, {}, view_->mapToScene(view_->cellRect(0, 1).center()).toPoint());
        QTRY_VERIFY(pixel(0, 1) != view_->background());  // 选取范围
        shot("in-place");
        QTest::mouseClick(win_, Qt::LeftButton, {}, view_->mapToScene(view_->cellRect(9, 5).center()).toPoint());
        QTRY_COMPARE(pixel(0, 1), view_->background());
        const auto drawn = [&] { return pixel(2, 1) != view_->background(); };
        QTRY_VERIFY(drawn());
        setClosing(workspaces_->current());  // 失去焦点，光标变为空心
        QTRY_VERIFY(!view_->hasActiveFocus());
        QVERIFY(drawn());
        setClosing(nullptr);
        QTRY_VERIFY(findView());
    }

    void restartAfterFailure() {
        run("echo broken; exit 7");
        const QString broken = current(), term = info(broken)->address();
        QTRY_COMPARE(info(broken)->exitCode(), 7);
        QTRY_VERIFY(shows("broken"));
        shot("exited");
        QTest::keyClick(win_, Qt::Key_Return);
        // 在原来的面板里用新的终端运行，旧的不再保留
        QTRY_VERIFY(info(broken)->address() != term);
        QTRY_VERIFY(!CerdrApi::of(engine_.get())->terminals()->find(term));
        QCOMPARE(current(), broken);
        QTRY_COMPARE(info(current())->exitCode(), 7);
        QTRY_VERIFY(findView());
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTRY_VERIFY2(order().size() == 1, qPrintable(state()));
        QTRY_VERIFY(findView());
    }

    // 更新程序后，之前启动的后台程序仍在运行：说明原因，换成新的以后按回车就能连接
    void oldServer() {
        engine_.reset();
        const QByteArray real = qgetenv("CERDR_DIR");
        QTemporaryDir other;
        qputenv("CERDR_DIR", other.path().toUtf8());
        QLocalServer old;
        QVERIFY(old.listen(other.path() + "/server.sock"));
        connect(&old, &QLocalServer::newConnection, &old, [&] {
            old.nextPendingConnection()->write("{\"t\":\"hello\",\"protocol\":1,\"caps\":[\"term\",\"status\",\"workspace\",\"tree\"]}\n");
        });
        engine_ = std::make_unique<QQmlApplicationEngine>();
        engine_->loadFromModule("Cerdr.Shell", "Main");
        win_ = qobject_cast<QQuickWindow*>(engine_->rootObjects().value(0));
        QVERIFY(win_);
        win_->requestActivate();
        const ServerLink* link = CerdrApi::of(engine_.get())->link();
        QTRY_VERIFY(link->error().contains("旧版本"));
        QTRY_VERIFY(item("disconnected")->isVisible());  // 这时还没有布局，也要看得见
        QCOMPARE(textOf("disconnectedTitle"), "没有连接到后台程序");
        QVERIFY(textOf("disconnectedNote").contains("旧版本"));
        QTest::qWait(50);
        shot("old-server");
        qputenv("CERDR_DIR", real);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(link->ready() && link->error().isEmpty());
        QTRY_VERIFY(!item("disconnected")->isVisible());
        workspaces_ = CerdrApi::of(engine_.get())->workspaces();
        QTRY_VERIFY(findView());
    }

    void links() {
        const auto at = [](const QString& text, const QString& part) {
            const qsizetype position = text.indexOf(part) + 1;
            for (const Link& l : findLinks(text, "/work"))
                if (l.from <= position && position < l.from + l.size)
                    return l.url + l.path + (l.line ? ":" + QString::number(l.line) : QString());
            return QString();
        };
        QCOMPARE(at("见 https://a.cn/x_(y)?q=1。然后", "a.cn"), "https://a.cn/x_(y)?q=1");
        QCOMPARE(at("(https://a.cn/x).", "a.cn"), "https://a.cn/x");
        QCOMPARE(at("修改了 src/main.cpp:42:7: 错误", "main"), "/work/src/main.cpp:42");
        QCOMPARE(at("打开“docs/说明.pdf”，", "说明"), "/work/docs/说明.pdf");
        QCOMPARE(at("⏺ Update(src/../a.h)", "a.h"), "/work/a.h");
        QCOMPARE(at("file:///tmp/a%20b.pdf", "tmp"), "/tmp/a b.pdf");
        QCOMPARE(at("~/notes.md.", "notes"), QDir::homePath() + "/notes.md");
        QCOMPARE(at("/work/a", "work"), "/work/a");
        // 是不是目录、存不存在，由后台查看
        QCOMPARE(at("在 src/ 里", "src"), "/work/src");
        QCOMPARE(at("/work/", "work"), "/work");
        // grep -n 的结果，后面紧接着那一行的内容
        QCOMPARE(at("todo.py:10:def load():", "todo"), "/work/todo.py:10");
        QCOMPARE(at("src/a.h:7:42", "a.h"), "/work/src/a.h:7");
        QCOMPARE(findLinks("todo.py:10:def load():", "/work").value(0).size, 10);
        QCOMPARE(findLinks("a.cpp:42:7: 错误", "/work").value(0).size, 10);
        for (const char* plain : {"hello world", "3.14", "a / b", "12:30:45", "//"}) QCOMPARE(at(plain, "").isEmpty(), true);
    }

    // 能点的文字看得出来：鼠标移上去有下划线，按住 Ctrl 时变成小手
    void linksLookClickable() {
        installEditor();
        const QString folder = makeFiles();
        type("cd " + folder + "; clear; echo '见 src/a.cpp:20 结束'");
        QTRY_VERIFY(view_->plainText().startsWith("见 src/a.cpp:20 结束"));
        const auto move = [&](int x, int y, Qt::KeyboardModifiers mods) {
            QTest::mouseEvent(QTest::MouseMove, win_, Qt::NoButton, mods, view_->mapToScene(view_->cellRect(x, y).center()).toPoint());
        };
        const auto shape = [&] { return win_->cursor().shape(); };  // 窗口实际使用的，不是元素自己的
        move(17, 0, {});
        QTRY_COMPARE(shape(), Qt::IBeamCursor);
        move(5, 0, Qt::ControlModifier);
        QTRY_COMPARE(shape(), Qt::PointingHandCursor);
        QTest::qWait(1500);  // 光标闪烁、画面更新以后仍是小手
        QCOMPARE(shape(), Qt::PointingHandCursor);
        QTest::keyRelease(win_, Qt::Key_Control);  // 鼠标不动，只松开和按下 Ctrl
        QTRY_COMPARE(shape(), Qt::IBeamCursor);
        QTest::keyPress(win_, Qt::Key_Control, Qt::ControlModifier);
        QTRY_COMPARE(shape(), Qt::PointingHandCursor);
        QTest::keyRelease(win_, Qt::Key_Control);
        QTRY_COMPARE(shape(), Qt::IBeamCursor);

        const auto underlined = [&](int x, int y) { return WindowTest::underlined(view_, x, y); };
        // 从头到尾，包括行号，不包括两边
        move(5, 0, {});
        QTRY_VERIFY(underlined(5, 0));
        shot("link");
        for (int x = 3; x <= 14; ++x) QVERIFY2(underlined(x, 0), qPrintable(QString::number(x)));
        QVERIFY(!underlined(2, 0) && !underlined(15, 0) && !underlined(0, 0));
        move(0, 0, {});
        QTRY_VERIFY(!underlined(5, 0));
        // 鼠标没有动，下面的内容变了
        move(5, 0, {});
        QTRY_VERIFY(underlined(5, 0));
        type("clear; echo plain text here");
        QTRY_VERIFY(view_->plainText().startsWith("plain text"));
        QTRY_VERIFY(!underlined(5, 0));
        // 折成两行的网址，两行都有
        const int columns = int(view_->width() / view_->cellRect(0, 0).width());
        type("clear; echo https://a.cn/" + QString(columns, 'x'));
        QTRY_VERIFY(view_->plainText().startsWith("https://a.cn/xx"));
        move(5, 0, {});
        QTRY_VERIFY(underlined(5, 0) && underlined(columns - 1, 0) && underlined(5, 1));
        QVERIFY(!underlined(20, 1));
        // 离开终端
        QTest::mouseEvent(QTest::MouseMove, win_, Qt::NoButton, {}, QPoint(20, win_->height() / 2));
        QTRY_VERIFY(!underlined(5, 0) && !underlined(5, 1));
    }

    // 只有真的存在的文件能点。目录要有能打开它的 mod 才能点
    void filesAndFolders() {
        installEditor();
        const QString folder = makeFiles();
        const auto underlined = [&](int x, int y) { return WindowTest::underlined(view_, x, y); };
        const auto move = [&](int x, int y) {
            QTest::mouseEvent(QTest::MouseMove, win_, Qt::NoButton, {}, view_->mapToScene(view_->cellRect(x, y).center()).toPoint());
        };
        // 第 0 行是文件，第 1 到 4 行是目录，后两行不存在
        type("cd " + folder + "/lib; clear; cd ..; for i in src/a.cpp:2:int src/ " + folder + "/lib " + folder + " ../ src/none.cpp node.js; do echo $i; done");
        QTRY_VERIFY(view_->plainText().contains("\nnode.js\n"));
        QTRY_COMPARE(info(current())->cwd(), folder);
        QTest::keyPress(win_, Qt::Key_Control, Qt::ControlModifier);
        QTRY_VERIFY(underlined(2, 0) && underlined(10, 0));
        QVERIFY(!underlined(11, 0));  // 不包括后面的内容
        QTest::qWait(300);
        for (int y = 1; y <= 6; ++y) QVERIFY2(!underlined(0, y), qPrintable(QString::number(y)));
        // 点目录与点普通文字相同
        QTest::mouseClick(win_, Qt::LeftButton, Qt::ControlModifier, view_->mapToScene(view_->cellRect(2, 1).center()).toPoint());
        QTest::qWait(200);
        QCOMPARE(workspaces_->current()->panels()->count(), 1);
        QCOMPARE(problem(), QString());

        // 装上能打开目录的 mod 以后可以点，打开的是那个目录；文件仍由原来的 mod 打开
        write("functions/x/browse.json", "{ \"id\": \"x/browse\", \"version\": 1, \"title\": \"查看目录\", \"description\": \"测试\","
              "\"input\": { \"folder\": { \"type\": \"path\", \"required\": true } } }");
        installMod("browser", "\"provides\": [\"x/browse\"]", "Panel { objectName: \"browser\"; property string shown: input.folder ?? \"\" }\n");
        write("mods/browser/triggers.json", "[{ \"on\": \"click.folder\", \"call\": \"x/browse\", \"input\": { \"folder\": \"$path\" } }]");
        QTest::keyPress(win_, Qt::Key_Control, Qt::ControlModifier);
        QTRY_VERIFY2(CerdrApi::of(engine_.get())->catalog()->mod("browser"), qPrintable(problem()));
        QTRY_VERIFY(underlined(0, 1) && underlined(0, 2) && underlined(0, 3) && underlined(0, 0));
        QVERIFY(!underlined(0, 5) && !underlined(0, 6));
        shot("folders");
        QTest::keyRelease(win_, Qt::Key_Control);
        clickLink(1, 1);
        QTRY_VERIFY(item("browser"));
        QCOMPARE(item("browser")->property("shown").toString(), folder + "/src");
        // 新建以后就能点，删除以后不能
        move(0, 6);
        QTest::qWait(200);
        QVERIFY(!underlined(0, 6));
        auto wiggle = [&, x = 0]() mutable { move(x = !x, 6); };
        QVERIFY(QFile(folder + "/node.js").open(QIODevice::WriteOnly));
        QTRY_VERIFY((wiggle(), underlined(0, 6)));
        QVERIFY(QFile::remove(folder + "/node.js"));
        QTRY_VERIFY((wiggle(), !underlined(0, 6)));
        QTest::mouseEvent(QTest::MouseMove, win_, Qt::NoButton, {}, QPoint(20, win_->height() / 2));
        QVERIFY(QDir(config() + "/mods/browser").removeRecursively() && QFile::remove(config() + "/functions/x/browse.json"));
        QTRY_VERIFY(!item("browser"));
    }

    // 终端换了目录，画面却没有变：相对路径也要按新的目录查看。后台每秒才查看一次目录，
    // cd 以后画面常常先变。鼠标不在终端里，以免 Qt 补发的悬停事件掩盖问题
    void linksFollowFolder() {
        installEditor();
        const QString folder = makeFiles();
        const auto underlined = [&](int x, int y) { return WindowTest::underlined(view_, x, y); };
        QTest::mouseEvent(QTest::MouseMove, win_, Qt::NoButton, {}, QPoint(20, win_->height() / 2));
        type("cd /; clear");
        QTRY_COMPARE(info(current())->cwd(), QString("/"));
        type("clear; echo src/a.cpp; sleep 1; cd " + folder);
        QTRY_VERIFY(view_->plainText().startsWith("src/a.cpp"));
        QTest::keyPress(win_, Qt::Key_Control, Qt::ControlModifier);
        QTest::qWait(500);
        QVERIFY(!underlined(3, 0));  // 在 / 中没有这个文件
        QTRY_COMPARE(info(current())->cwd(), folder);
        QTRY_VERIFY(underlined(3, 0));
        QTest::keyRelease(win_, Qt::Key_Control);
    }

    // 单独按住 Ctrl 一会儿，屏幕上能点的都有下划线，不论鼠标在哪里
    void ctrlShowsLinks() {
        const auto underlined = [&](int x, int y) { return WindowTest::underlined(view_, x, y); };
        const auto hold = [&] { QTest::keyPress(win_, Qt::Key_Control, Qt::ControlModifier); };
        const auto release = [&] { QTest::keyRelease(win_, Qt::Key_Control); };
        QTest::mouseEvent(QTest::MouseMove, win_, Qt::NoButton, {}, QPoint(20, win_->height() / 2));
        installEditor();
        const QString folder = makeFiles();
        type("cd " + folder + "; clear; echo 'src/a.cpp:20 plain https://a.cn/b. ./说明 end'; sleep 1.5; echo lib/z.h");
        QTRY_VERIFY(view_->plainText().startsWith("src/a.cpp:20 plain"));
        QVERIFY(!underlined(5, 0));
        hold();
        QVERIFY(!underlined(5, 0));  // 不是立即显示
        QTRY_VERIFY(underlined(5, 0) && underlined(38, 0));  // 查看的结果可能先后到达
        shot("links");
        // 路径 0–11，网址 19–32，不包括句号，汉字占两格 35–40
        for (const int x : {0, 11, 19, 32, 35, 38, 40}) QVERIFY2(underlined(x, 0), qPrintable(QString::number(x)));
        for (const int x : {12, 14, 18, 33, 34, 41, 43}) QVERIFY2(!underlined(x, 0), qPrintable(QString::number(x)));
        QTRY_VERIFY(view_->plainText().contains("\nlib/z.h"));  // 按住期间新的输出
        QTRY_VERIFY(underlined(3, 1));
        release();
        QTRY_VERIFY(!underlined(5, 0) && !underlined(19, 0) && !underlined(3, 1));

        // 没有 mod 能打开的不显示，点击时与普通文字相同
        hold();
        QTRY_VERIFY(underlined(5, 0));
        write("triggers.json", "[{ \"on\": \"click.path\", \"call\": \"x/none\" }]\n");
        QTRY_VERIFY(!underlined(5, 0) && underlined(19, 0));  // 网址由系统打开
        QTest::mouseClick(win_, Qt::LeftButton, Qt::ControlModifier, view_->mapToScene(view_->cellRect(5, 0).center()).toPoint());
        QTest::qWait(100);
        QCOMPARE(problem(), QString());
        release();
        QVERIFY(QFile::remove(config() + "/triggers.json"));
        QTest::mouseEvent(QTest::MouseMove, win_, Qt::NoButton, {}, QPoint(20, win_->height() / 2));

        // 快捷键不显示，已经显示的也收起
        hold();
        QTest::keyClick(win_, Qt::Key_L, Qt::ControlModifier);
        QTest::qWait(500);
        QVERIFY(!underlined(5, 0));
        release();
        type("clear; echo src/a.cpp");
        QTRY_VERIFY(view_->plainText().startsWith("src/a.cpp\n"));
        hold();
        QTRY_VERIFY(underlined(5, 0));
        QTest::keyClick(win_, Qt::Key_Shift, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(!underlined(5, 0));
        release();
        // 按住时切换到别的窗口，松开时这个窗口不知道
        hold();
        QTRY_VERIFY(underlined(5, 0));
        QFocusEvent out(QEvent::FocusOut), in(QEvent::FocusIn);
        QCoreApplication::sendEvent(win_, &out);
        QTRY_VERIFY(!underlined(5, 0));
        QCoreApplication::sendEvent(win_, &in);
        release();
        QTRY_VERIFY(findView());
    }

    // 手动检查其它程序的界面：设置 CERDR_TEST_COMMAND 和 CERDR_SHOTS 后查看截图
    void otherProgram() {
        const QString command = qEnvironmentVariable("CERDR_TEST_COMMAND");
        if (command.isEmpty()) QSKIP("没有设置 CERDR_TEST_COMMAND");
        type("clear; cd " + QDir::currentPath() + " && " + command);
        QTest::qWait(qEnvironmentVariableIntValue("CERDR_TEST_WAIT"));
        shot("program");
        view_->window()->resize(700, 500);
        QTest::qWait(1200);
        shot("program-small");
    }
};

CERDR_TEST_MAIN(TerminalTest)
#include "terminal_test.moc"
