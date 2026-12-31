// 功能调用：审阅、标题栏、供 agent 阅读的说明。
#include <QJsonArray>
#include <QJsonDocument>
#include <QClipboard>
#include <QElapsedTimer>
#include <QGuiApplication>

#include <QRandomGenerator>
#include <QRegularExpression>

#include "compare.h"
#include "window_test.h"

class ReviewTest : public WindowTest {
    Q_OBJECT
    // 把 compareLines 的结果套用到原来的内容上，同时检查行号和没有改动的部分
    static QString applied(const QString& before, const QString& hunks) {
        const QStringList old = before.split('\n');
        QStringList now;
        qsizetype at = 0;
        for (const QString& line : hunks.split('\n')) {
            static const QRegularExpression head("^@@ -(\\d+),(\\d+) \\+(\\d+),(\\d+) @@$");
            if (const auto m = head.match(line); m.hasMatch()) {
                const qsizetype from = m.captured(1).toInt() - (m.captured(2).toInt() > 0);
                while (at < from) now.append(old[at++]);
                if (now.size() != m.captured(3).toInt() - (m.captured(4).toInt() > 0)) return "行号不对：" + line;
            } else if (line.startsWith('+')) {
                now.append(line.mid(1));
            } else if (!line.isEmpty()) {
                if (old.value(at) != line.mid(1)) return "内容不对：" + line;
                if (line[0] == ' ') now.append(old[at]);
                ++at;
            }
        }
        while (at < old.size()) now.append(old[at++]);
        return now.join('\n');
    }

    // 点击改动中的一行。看不见时先滚动过去
    void clickItem(QQuickItem* i) {
        QVERIFY(i);
        QMetaObject::invokeMethod(item("changes"), "positionViewAtIndex", i->parentItem()->property("index").toInt(), 1);
        win_->grabWindow();
        clickOn(i);
    }
    void clickOn(QQuickItem* i) {
        QVERIFY(i);
        QTest::mouseClick(win_, Qt::LeftButton, {}, i->mapToScene({i->width() / 2, i->height() / 2}).toPoint());
    }
    void compose(const QString& text) {  // 用输入法在有焦点的输入框中写
        QInputMethodEvent commit("", {});
        commit.setCommitString(text);
        QCoreApplication::sendEvent(win_->activeFocusItem(), &commit);
    }

private slots:
    void compare() {
        QCOMPARE(compareLines("a\nb\n", "a\nb\n"), "");
        QCOMPARE(compareLines("", ""), "");
        QCOMPARE(compareLines("", "a\nb\n"), "@@ -0,0 +1,2 @@\n+a\n+b\n");
        QCOMPARE(compareLines("a\n", ""), "@@ -1,1 +0,0 @@\n-a\n");
        QCOMPARE(compareLines("1\n2\n3\n4\n5\n6\n7\n8\n", "1\n2\n3\n4\nfive\n6\n7\n8\n"),
                 "@@ -2,7 +2,7 @@\n 2\n 3\n 4\n-5\n+five\n 6\n 7\n 8\n");
        QCOMPARE(compareLines("a\nb", "a\nb\n"), "@@ -1,2 +1,2 @@\n a\n-b\n\\ No newline at end of file\n+b\n");
        QCOMPARE(compareLines("a\nb", "x\nb"), "@@ -1,2 +1,2 @@\n-a\n+x\n b\n\\ No newline at end of file\n");
        // 与 git 的结果比较：能还原，并且改动不会更多
        QRandomGenerator random(7);
        const QString place = dir_.path() + "/compare";
        QVERIFY(QDir().mkpath(place));
        const auto put = [&](const QString& name, const QString& text) {
            QFile f(place + '/' + name);
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write(text.toUtf8()) == text.size());
        };
        for (int round = 0; round < 60; ++round) {
            QStringList old, now;
            const int count = random.bounded(60), kinds = 2 + random.bounded(12);
            for (int i = 0; i < count; ++i) old.append(QString::number(random.bounded(kinds)));
            for (const QString& line : std::as_const(old)) {
                const int what = random.bounded(8);
                if (what == 0) now.append(QString::number(random.bounded(kinds)));  // 换掉
                if (what == 1) now << line << "new";
                if (what > 2) now.append(line);
            }
            const QString a = old.isEmpty() ? "" : old.join('\n') + '\n', b = now.isEmpty() ? "" : now.join('\n') + '\n';
            const QString hunks = compareLines(a, b);
            QCOMPARE(applied(a, hunks), b);
            const auto changes = [](const QString& text) {
                return std::ranges::count_if(text.split('\n'), [](const QString& l) {
                    return (l.startsWith('+') || l.startsWith('-')) && !l.startsWith("+++") && !l.startsWith("---");
                });
            };
            put("a", a);
            put("b", b);
            QProcess git;
            git.start("git", {"diff", "--no-index", "--minimal", place + "/a", place + "/b"});
            QVERIFY(git.waitForFinished(5000));
            QCOMPARE(changes(hunks), changes(QString::fromUtf8(git.readAllStandardOutput())));
        }
        // 很大而且完全不同的文件，也不能让窗口停住
        QString large, other;
        for (int i = 0; i < 40000; ++i) {
            large += "line " + QString::number(i) + '\n';
            other += "other " + QString::number(i) + '\n';
        }
        QElapsedTimer t;
        t.start();
        const QString all = compareLines(large, other);
        QVERIFY2(t.elapsed() < 1500, qPrintable(QString::number(t.elapsed())));
        QCOMPARE(applied(large, all), other);
    }

    // 标题栏：换用另一个 mod、固定使用、放大。agent 一直在等的那次审阅不受影响
    void panelBar() {
        const QString shell = current(), repo = dir_.path() + "/bar/repo";
        QVERIFY(QDir().mkpath(repo));
        const auto git = [&](const QStringList& args) {
            QProcess p;
            p.setWorkingDirectory(repo);
            p.start("git", QStringList{"-c", "user.name=t", "-c", "user.email=t@example.com"} + args);
            QVERIFY(p.waitForFinished(5000) && p.exitCode() == 0);
        };
        const auto put = [&](const QString& name, const QByteArray& content) {
            QFile f(repo + '/' + name);
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write(content) == content.size());
        };
        QByteArray code;
        for (int i = 1; i <= 30; ++i) code += "int value" + QByteArray::number(i) + " = " + QByteArray::number(i) + ";\n";
        put("main.cpp", code);
        git({"init", "-q"});
        git({"add", "."});
        git({"commit", "-qm", "1"});
        put("main.cpp", code.replace("int value12 = 12;", "int value12 = compute(12);").replace("int value20 = 20;\n", ""));
        const QString longLine = QString("很长的一行，").repeated(20) + "到这里结束";
        put("新的说明.md", "第一行\n" + longLine.toUtf8() + "\n");

        // 只有一个 mod 能做时，标题栏上只有标题
        openPanel({{"function", "diff.view"}, {"input", QJsonObject{{"repo", repo}}}});
        QTRY_VERIFY(item("review") && item("panelBar"));
        QCOMPARE(items("panelBar").size(), 2);  // 旁边的终端也有
        QVERIFY(!item("use-review") || !item("use-review")->isVisible());
        QVERIFY(!item("pin")->isVisible() && item("maximize")->isVisible());
        for (const char* name : {"maximize", "closePanel", "button-review"}) {  // 按钮上真的有图标
            const auto inside = allItems(item(name));
            QVERIFY2(std::ranges::any_of(inside, [](QQuickItem* i) { return i->property("ready").toBool(); }), name);
        }
        QTRY_VERIFY(textOf("about").startsWith("2 个文件"));
        QTest::qWait(50);
        shot("bar");

        // 装上另一个之后，正在显示的不变，标题栏上可以切换
        for (const char* name : {"Main.qml", "mod.json", "diff.js", "columns.svg"}) {
            QFile f(QStringLiteral(CERDR_EXAMPLES "/mods/side-by-side/") + name);
            QVERIFY(f.open(QIODevice::ReadOnly));
            write(QStringLiteral("mods/side-by-side/") + name, QString::fromUtf8(f.readAll()));
        }
        QTRY_VERIFY(item("use-review") && item("use-review")->isVisible() && item("use-side-by-side"));
        QVERIFY(item("review"));
        clickBar("review", "closePanel");
        QTRY_VERIFY(!item("review") && !item("panelBar"));
        QTRY_VERIFY(findView());

        // agent 发起，先由新安装的显示
        run("cd '" + repo + "'; cerdr call diff.view --repo . --wait > ../out.txt; cerdr call diff.view --repo . --wait > ../again.txt; read x");
        const QString agent = current();
        QTRY_VERIFY(item("sideBySide"));
        QTRY_COMPARE(item("columns")->property("count").toInt(), 21);
        QTest::qWait(50);
        // 太长的行自动换行，全部看得见
        const auto texts = allItems(item("columns"));
        const auto wrapped = std::ranges::find_if(texts, [&](QQuickItem* i) { return i->property("text") == longLine; });
        QVERIFY(wrapped != texts.end());
        QVERIFY((*wrapped)->property("lineCount").toInt() > 1 && !(*wrapped)->property("truncated").toBool());
        QVERIFY((*wrapped)->property("contentWidth").toReal() <= (*wrapped)->width());
        QVERIFY((*wrapped)->parentItem()->height() >= (*wrapped)->property("contentHeight").toReal());
        shot("side-by-side");
        QTest::mouseClick(win_, Qt::LeftButton, {}, middle("opinion"));
        QTRY_VERIFY(item("opinion")->hasActiveFocus());
        for (const char c : QByteArray("half")) QTest::keyClick(win_, c);

        // 工具栏上一个功能只有一个按钮，高亮的是正在显示它的 mod
        QVERIFY(item("button-side-by-side") && item("button-side-by-side")->property("selected").toBool());
        QVERIFY(!item("button-review"));
        // 从菜单中打开能做同一件事的另一个，是换成它，不是再打开一个。菜单自己没有标题栏
        QTest::keyClick(win_, Qt::Key_P, kCtrlShift);
        QTRY_VERIFY(item("mod-review"));
        QCOMPARE(items("panelBar").size(), 2);
        QCOMPARE(textOf("note-review"), "代替“左右对照”");
        QCOMPARE(textOf("note-side-by-side"), "已打开");
        QCOMPARE(textOf("note-terminal"), "再开一个（已有 1 个）");
        QTest::qWait(50);
        shot("mod-menu-notes");
        // 已经打开的，选择它是转到它，不是关闭它
        click("mod-side-by-side");
        QTRY_VERIFY(!item("modMenu"));
        QTRY_VERIFY(item("opinion")->hasActiveFocus());
        QCOMPARE(workspace(agent)->panels()->count(), 2);
        QTest::keyClick(win_, Qt::Key_P, kCtrlShift);
        QTRY_VERIFY(item("mod-review"));
        click("mod-review");
        QTRY_COMPARE(question(), "离开“左右对照”？\n意见还没有提交");
        agree();
        QTRY_VERIFY(item("review") && !item("sideBySide"));
        QCOMPARE(workspace(agent)->panels()->count(), 2);
        QCOMPARE(workspace(agent)->asks(), "审阅代码改动");
        QTRY_VERIFY(item("button-review") && item("button-review")->property("selected").toBool() && !item("button-side-by-side"));
        click("use-side-by-side");
        QTRY_COMPARE(textOf("opinion"), "half");
        QTRY_VERIFY(item("opinion")->hasActiveFocus());

        // 有没提交的内容，先确认
        click("use-review");
        QTRY_VERIFY(!closingPanel().isEmpty());
        QTest::qWait(50);
        shot("bar-ask");
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(closingPanel().isEmpty());
        QVERIFY(item("sideBySide"));
        QTRY_VERIFY(item("opinion")->hasActiveFocus());
        click("use-review");
        QTRY_VERIFY(!closingPanel().isEmpty());
        agree();
        QTRY_VERIFY(item("review") && !item("sideBySide"));
        QTRY_VERIFY(textOf("about").startsWith("2 个文件"));
        QCOMPARE(workspace(agent)->asks(), "审阅代码改动");
        QCOMPARE(item("review")->property("call").toString().isEmpty(), false);
        // 换回来时，写了一半的还在
        click("use-side-by-side");
        QTRY_COMPARE(textOf("opinion"), "half");
        const auto call = [&] { return item("sideBySide") ? item("sideBySide")->property("call").toString() : QString(); };
        const QString first = call();
        QTest::mouseClick(win_, Qt::LeftButton, {}, middle("done"));
        const auto result = [&](const char* name) {
            QFile f(repo + "/../" + name);
            return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
        };
        QTRY_VERIFY2(result("out.txt").contains("half"), qPrintable(result("out.txt")));

        // 固定使用：临时换用别的，下次仍是固定的
        QTRY_VERIFY(!call().isEmpty() && call() != first);  // 第二次发起，最近选的是它
        click("use-review");
        QTRY_VERIFY(item("review"));
        click("pin");
        const Catalog* catalog = CerdrApi::of(engine_.get())->catalog();
        QTRY_COMPARE(catalog->function("diff.view")->pinned, "review");
        QTest::qWait(50);
        shot("bar-pinned");
        click("use-side-by-side");
        QTRY_VERIFY(item("sideBySide"));
        QCOMPARE(catalog->function("diff.view")->providers.value(0), "review");

        // 放大：占满工作区，终端不显示，尺寸不变；打开新的面板时还原
        const int columns = view_->columns();
        const qreal before = item("sideBySide")->width();
        QTRY_VERIFY(item("maximize") && item("maximize")->isVisible());
        clickBar("side-by-side", "maximize");
        QTRY_COMPARE(item("sideBySide")->width(), item("sideBySide")->window()->width() - 250.0);
        QVERIFY(!view_->isVisible());
        QTRY_VERIFY(item("opinion")->hasActiveFocus());
        QTest::qWait(50);
        shot("bar-maximized");
        QTest::keyClick(win_, Qt::Key_M, kCtrlShift);
        QTRY_COMPARE(item("sideBySide")->width(), before);
        QTRY_VERIFY(view_->isVisible());
        QCOMPARE(view_->columns(), columns);
        QTest::keyClick(win_, Qt::Key_M, kCtrlShift);
        QTRY_VERIFY(!view_->isVisible());
        openPanel({{"function", "terminal.open"}});
        QTRY_VERIFY(view_->isVisible() && item("sideBySide")->width() == before);
        // 被放大的终端挡住时，点工具栏上的按钮是显示它，不是关闭它
        const auto hide = [&] {
            for (QObject* o : workspace(agent)->panels()->items())
                if (auto* p = static_cast<PanelInfo*>(o); p->function() == "terminal.open") return p->setMaximized(true);
        };
        const auto shown = [&](const char* name) { return item(name) && item(name)->isVisible(); };
        hide();
        QTRY_VERIFY(!shown("sideBySide"));
        CerdrApi::of(engine_.get())->toggle("side-by-side", {});
        QTRY_VERIFY(shown("sideBySide") && item("opinion")->hasActiveFocus());
        QTRY_COMPARE(view_ && workspace(agent)->panels()->count() == 3, true);
        QCOMPARE(items("panelBar").size(), 3);  // 两个终端也各有一个
        for (QQuickItem* bar : items("panelBar"))
            if (bar->property("target").value<PanelInfo*>()->function() == "diff.view")
                QTest::mouseClick(win_, Qt::LeftButton, {},
                                  items("closePanel", bar)[0]->mapToScene({13, 11}).toPoint());
        QTRY_VERIFY(!item("sideBySide"));
        QTRY_VERIFY(result("again.txt").contains("cancelled"));
        QTRY_VERIFY(findView());
        // 没有打开时从菜单打开，与按工具栏上的按钮相同：有标题栏，显示当前目录所在的仓库
        QTRY_COMPARE(workspace(agent)->repo(), QFileInfo(repo).canonicalFilePath());
        CerdrApi::of(engine_.get())->toggle("side-by-side", {});
        QTRY_VERIFY(item("sideBySide") && item("panelBar"));
        QCOMPARE(item("sideBySide")->property("input").toMap()["repo"].toString(), QFileInfo(repo).canonicalFilePath());
        CerdrApi::of(engine_.get())->toggle("side-by-side", {});
        QTRY_VERIFY(!item("sideBySide"));
        QTRY_VERIFY(findView());
        const int narrow = view_->columns();
        QTest::keyClick(win_, Qt::Key_M, kCtrlShift);
        QTRY_VERIFY(view_->columns() > narrow * 1.8);
        QTest::keyClick(win_, Qt::Key_M, kCtrlShift);
        QTRY_COMPARE(view_->columns(), narrow);
        QVERIFY2(problem().isEmpty(), qPrintable(problem()));

        // 换成一个打不开的：说明原因，仍显示原来的，写了一半的内容不受影响
        installMod("bad", "\"provides\": [\"diff.view\"]", "Panel { oops: 1 }\n");
        QTRY_VERIFY(catalog->mod("bad"));
        openPanel({{"function", "diff.view"}, {"input", QJsonObject{{"repo", repo}}}});
        QTRY_VERIFY(item("review") && item("use-bad"));
        click("use-bad");
        QTRY_VERIFY2(problem().contains("“bad”有错误"), qPrintable(problem()));
        QTRY_VERIFY(workspace(agent)->openMods().contains("review"));
        QVERIFY(item("review"));
        win_->setProperty("problem", "");
        click("use-bad");
        QTRY_VERIFY2(problem().contains("修好以后才能使用"), qPrintable(problem()));
        QVERIFY(QDir(config() + "/mods/bad").removeRecursively());
        QTRY_VERIFY(!item("use-bad"));
        win_->setProperty("problem", "");

        // 已经打开的面板被挡住时，用户再次打开、agent 有新的请求，都要显示出来
        hide();
        QTRY_VERIFY(!shown("review"));
        CerdrApi::of(engine_.get())->call("diff.view", {{"repo", repo}});
        QTRY_VERIFY(shown("review"));
        hide();
        QTRY_VERIFY(!shown("review"));
        CerdrApi::of(engine_.get())->link()->request(
            "call.start", {{"function", "diff.view"}, {"input", QJsonObject{{"repo", repo}}},
                           {"term", workspace(agent)->terminals().constFirst()->address()}}, nullptr);
        QTRY_VERIFY(shown("review"));
        QCOMPARE(workspace(agent)->asks(), "审阅代码改动");

        // 标题栏也可以换成用户的。改坏时仍显示之前的版本；一开始就打不开的，改用自带的
        const QString frame = "\"provides\": [\"panel.bar\"], \"scope\": \"panel\"";
        installMod("my-bar", frame, "Panel { objectName: \"myBar\"; implicitHeight: 40\n"
                                    "Text { objectName: \"myTitle\"; text: target.title } }\n");
        QTRY_VERIFY(item("myBar") && !item("panelBar"));
        QStringList titles;
        for (const QQuickItem* i : items("myTitle")) titles << i->property("text").toString();
        QVERIFY2(titles.size() == 3 && titles.contains(item("review")->property("title").toString()), qPrintable(titles.join('\n')));
        QTRY_COMPARE(item("myBar")->height(), 40.0);
        installMod("my-bar", frame, "Panel { oops: 1 }\n");
        QTRY_VERIFY2(problem().contains("“my-bar”有错误"), qPrintable(problem()));
        QVERIFY(item("myBar") && !item("panelBar"));
        QVERIFY(QDir(config() + "/mods/my-bar").removeRecursively());
        QTRY_VERIFY(item("panelBar") && !item("myBar"));
        installMod("bad-bar", frame, "Panel { oops: 1 }\n");
        QTRY_VERIFY2(problem().contains("“bad-bar”有错误"), qPrintable(problem()));
        QTRY_VERIFY(item("panelBar") && item("panelBar")->height() == 28);
        QVERIFY(shown("review"));
        QVERIFY(QDir(config() + "/mods/bad-bar").removeRecursively());
        QTRY_VERIFY(!catalog->mod("bad-bar"));
        win_->setProperty("problem", "");

        CerdrApi::of(engine_.get())->pin("diff.view", "");
        QVERIFY(QDir(config() + "/mods/side-by-side").removeRecursively());
        QTRY_COMPARE(catalog->function("diff.view")->providers, QStringList{"review"});
        QCOMPARE(catalog->function("diff.view")->pinned, QString());
        CerdrApi::of(engine_.get())->link()->request("workspace.close", {{"workspace", agent}}, nullptr);
        QTRY_COMPARE(order(), QStringList{shell});
        QTRY_VERIFY(findView());
    }

    // 自带的 mod 与用户的 mod 一样，只能使用公开接口
    // agent 在自己的终端里请用户审阅改动，用户写下意见，agent 得到结果
    void review() {
        const QString repo = QFileInfo(dir_.path()).canonicalFilePath() + "/repo", shell = current();
        const auto put = [&](const QString& name, const QByteArray& content) {
            QDir().mkpath(QFileInfo(repo + '/' + name).path());
            QFile f(repo + '/' + name);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(content);
        };
        const auto git = [&](const QStringList& args) {
            QProcess p;
            p.setWorkingDirectory(repo);
            p.start("git", QStringList{"-c", "user.name=a", "-c", "user.email=a@example.com"} + args);
            QVERIFY(p.waitForFinished(5000) && p.exitCode() == 0);
        };
        QByteArray code;
        for (int i = 1; i <= 80; ++i) code += "int value" + QByteArray::number(i) + " = " + QByteArray::number(i) + ";\n";
        put("src/main.cpp", code);
        put("README.md", "# 说明\n第一段\n");
        git({"init", "-q"});
        git({"add", "."});
        git({"commit", "-qm", "1"});
        code.replace("int value40 = 40;", "int value40 = compute(40);  // 改为计算");
        code.replace("int value70 = 70;\n", "");
        put("src/main.cpp", code);
        put("README.md", "# 说明\n第一段\n第二段\n");
        put("docs/new file.md", "新文件\n");
        put("image.bin", QByteArray("\0\1\2", 3));
        const auto result = [&](const QString& name) {
            QFile f(repo + "/../" + name);
            return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
        };
        const auto lines = [&](const QString& text) {
            screenshot();
            for (QQuickItem* i : items("line"))
                if (i->isVisible() && i->property("row").toMap()["text"].toString().contains(text)) return i;
            return static_cast<QQuickItem*>(nullptr);
        };

        // 用户正在另一个工作区里工作，不受打扰
        run("cd '" + repo + "'; " + report("state=working") + "read x; cerdr call diff.view --repo . --wait > ../out.txt; echo $? > ../code.txt; " +
            report("state=idle") + "read y; cerdr call diff.view --repo . --wait > ../again.txt; cat");
        const QString agent = current();
        QTRY_COMPARE(info(agent)->status().state, "working");
        QTRY_COMPARE(info(agent)->cwd(), repo);
        workspace(shell)->select();
        QTRY_VERIFY(findView());
        CerdrApi::of(engine_.get())->link()->send({{"t", "term.text"}, {"term", info(agent)->address()}, {"text", "\r"}});
        QTRY_COMPARE(workspace(agent)->asks(), "审阅代码改动");
        QCOMPARE(waiting().value(0), agent);
        QCOMPARE(current(), shell);
        QVERIFY(view_->hasActiveFocus());
        shot("review-waiting");
        QTest::keyClick(win_, Qt::Key_J, kCtrlShift);
        QTRY_COMPARE(current(), agent);
        QTRY_VERIFY(item("about") && textOf("about").startsWith("4 个文件"));
        QVERIFY2(problem().isEmpty(), qPrintable(problem()));
        QTRY_COMPARE(items("file").size(), 4);
        git({"diff", "--cached", "--quiet"});  // 仓库的索引没有变
        QTRY_VERIFY(lines("compute(40)"));
        QTest::qWait(50);
        shot("review");
        const QSize normal = win_->size();  // 窗口较宽时，文件列表在左边
        win_->resize(1900, 900);
        const auto left = [&](const char* name) { return item(name)->mapToScene({0, 0}); };
        QTRY_VERIFY(left("files").x() < left("changes").x() && left("files").y() == left("changes").y());
        click("file");
        QTest::qWait(50);
        shot("review-wide");
        win_->resize(normal);
        QTRY_COMPARE(left("files").x(), left("changes").x());
        // 拖动它左边的分界线。layout 写的是像素，窗口窄时最多占 60%；用户拖得更宽时以用户的为准
        const auto width = [&] { return item("review")->width(); };
        QTRY_COMPARE(width(), 570.0);
        const QPoint line = middle("divider");
        QTest::mousePress(win_, Qt::LeftButton, {}, line);
        for (int k = 1; k <= 5; ++k) QTest::mouseMove(win_, line - QPoint(20 * k, 0), 5);
        QTRY_COMPARE(width(), 670.0);
        QTest::mouseRelease(win_, Qt::LeftButton, {}, line - QPoint(100, 0));
        QTest::qWait(100);
        QCOMPARE(width(), 670.0);

        // 在一行上写意见。Esc 放弃，Ctrl+回车确定，点击可以修改
        clickItem(lines("compute(40)"));
        QTRY_VERIFY(win_->activeFocusItem() && win_->activeFocusItem()->objectName() == "commentEdit");
        compose("不要");
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("commentEdit"));
        QCOMPARE(items("note").size(), 0);
        clickItem(lines("compute(40)"));
        QTRY_VERIFY(item("commentEdit") && item("commentEdit")->hasActiveFocus());
        compose("这里为什么要计算？");
        QCOMPARE(offered(), QStringList({"Ctrl+Enter", "Esc"}));
        QTest::qWait(50);
        const QQuickItem* keep = item("keepComment");  // 按钮没有被挡住
        QVERIFY(keep && keep->mapToScene({0, keep->height()}).y() <= item("summary")->mapToScene({0, 0}).y());
        shot("review-writing");
        QTest::keyClick(win_, Qt::Key_Return, Qt::ControlModifier);
        QTRY_COMPARE(items("note").size(), 1);
        clickItem(lines("第二段"));
        QTRY_VERIFY(item("commentEdit") && item("commentEdit")->hasActiveFocus());
        compose("写详细一些");  // 直接提交，没有按确定的也算在内

        // 关闭窗口再打开，意见还在；agent 继续修改，意见跟着那一行移动
        QTest::keyClick(win_, Qt::Key_Return, Qt::ControlModifier);
        QTRY_COMPARE(items("note").size(), 2);
        // 鼠标移到意见上出现 ✕，点击删除，不会变成修改
        clickItem(lines("第一段"));
        QTRY_VERIFY(item("commentEdit") && item("commentEdit")->hasActiveFocus());
        compose("多余的");
        QTest::keyClick(win_, Qt::Key_Return, Qt::ControlModifier);
        QTRY_COMPARE(items("note").size(), 3);
        QTest::qWait(50);
        const auto note = [&](const QString& text) -> QQuickItem* {
            for (QQuickItem* i : items("note"))
                for (const QQuickItem* c : allItems(i))
                    if (c->property("text").toString() == text) return i;
            return nullptr;
        };
        QTRY_VERIFY(note("多余的"));
        QTest::mouseMove(win_, note("多余的")->mapToScene({20, 10}).toPoint());
        QTRY_VERIFY(items("removeNote", note("多余的")).value(0) && items("removeNote", note("多余的"))[0]->isVisible());
        clickItem(items("removeNote", note("多余的"))[0]);
        QTRY_COMPARE(items("note").size(), 2);
        QTest::qWait(50);
        QVERIFY(!note("多余的") && !item("commentEdit"));
        QTest::qWait(500);
        engine_.reset();
        code.prepend("// 新的第一行\n");
        put("src/main.cpp", code);
        openWindow();
        QTRY_COMPARE(current(), agent);
        QTRY_COMPARE(item("review") ? item("review")->property("comments").toList().size() : -1, 2);
        QTRY_VERIFY(lines("compute(40)"));
        QTRY_VERIFY(!item("review")->property("loading").toBool());
        clickItem(lines("第一段"));
        QTRY_VERIFY(item("commentEdit") && item("commentEdit")->hasActiveFocus());
        compose("第三条");
        QTest::qWait(50);
        shot("review-comments");
        QCOMPARE(result("code.txt"), QString());
        click("submit");
        QTRY_COMPARE(result("code.txt"), "0\n");
        QTRY_VERIFY(!item("review"));
        const QString text = result("out.txt");
        const QJsonObject r = QJsonDocument::fromJson(text.mid(text.indexOf('{')).toUtf8()).object();
        QCOMPARE(r["status"], "completed");
        const QJsonArray comments = r["output"]["comments"].toArray();
        QCOMPARE(comments.size(), 3);
        QCOMPARE(comments[0], (QJsonObject{{"file", "src/main.cpp"}, {"line", 41}, {"side", "new"},
                                           {"code", "int value40 = compute(40);  // 改为计算"}, {"text", "这里为什么要计算？"}}));
        QCOMPARE(comments[1]["file"], "README.md");
        QCOMPARE(comments[1]["line"], 3);
        QCOMPARE(comments[2]["text"], "第三条");
        QTRY_COMPARE(workspace(agent)->asks(), QString());

        // 取消：写了意见时先确认
        QTRY_VERIFY(findView());
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(item("review") && lines("compute(40)"));
        clickItem(lines("compute(40)"));
        QTRY_VERIFY(item("commentEdit") && item("commentEdit")->hasActiveFocus());
        compose("x");
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTRY_COMPARE(question(), "关闭“审阅”？\n有 1 条意见还没有提交");
        agree();
        QTRY_VERIFY(result("again.txt").contains("\"cancelled\""));
        QVERIFY2(problem().isEmpty(), qPrintable(problem()));

        // 用户自己从工具栏打开，写好的意见填入 agent 的终端，不会自动按回车
        QTRY_VERIFY(findView());
        click("button-review");
        QTRY_VERIFY(item("review") && lines("第二段"));
        clickItem(lines("第二段"));
        QTRY_VERIFY(item("commentEdit") && item("commentEdit")->hasActiveFocus());
        compose("改短");
        QTest::qWait(50);
        shot("review-own");
        click("submit");
        QTRY_VERIFY(!item("review"));
        QTRY_VERIFY(findView());
        QTRY_VERIFY(shows("README.md 第 3 行 `第二段`：改短"));
        workspaces_->closeNow(workspace(agent));
        QTRY_VERIFY(!workspace(agent));
    }

    // 询问是否让 Claude Code 使用功能。它自己出现，因此回车不能当作同意
    void agentGuide() {
        QTRY_VERIFY(findView());
        QVERIFY(!item("agentGuide"));  // 没有安装 Claude Code
        const QString shell = current();
        const auto known = [&] { return CerdrApi::of(engine_.get())->guide()->functions().size(); };
        const qsizetype before = known();  // 之前的测试装上的 mod 也可能带有功能
        const QString claude = dir_.path() + "/claude", file = claude + "/skills/cerdr/SKILL.md";
        QVERIFY(QDir().mkpath(claude));
        engine_.reset();
        openWindowAt(shell);
        QTRY_VERIFY(item("agentGuide"));
        QTRY_VERIFY(!findView());
        QTRY_COMPARE(items("guideFunction").size(), before);
        QTest::qWait(50);
        shot("guide");
        QTest::keyClick(win_, Qt::Key_Return);
        QTest::keyClick(win_, Qt::Key_Escape);
        // 接着问另一件：写入之前先显示对比
        const auto about = [&] { return item("agentGuide") ? item("agentGuide")->property("confirm").toBool() ? "confirm" : "functions" : ""; };
        QTRY_COMPARE(about(), "confirm");
        QTest::qWait(50);
        shot("guide-confirm");
        QTest::keyClick(win_, Qt::Key_Return);
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("agentGuide"));
        QTRY_VERIFY(findView());
        QVERIFY(!QFile::exists(file) && !QFile::exists(claude + "/settings.json"));
        engine_.reset();
        openWindowAt(shell);  // 没有回答，再次询问
        QTRY_VERIFY(item("agentGuide"));
        click("guide-install");
        QTRY_VERIFY(QFile::exists(file));
        QTRY_COMPARE(about(), "confirm");
        click("guide-on");
        QTRY_VERIFY(!item("agentGuide"));
        QTRY_VERIFY(CerdrApi::of(engine_.get())->confirm()->on());
        QVERIFY(!QFile::exists(claude + "/settings.json"));
        QTRY_VERIFY(findView());

        // 新装的 mod 带来新的功能
        write("functions/x/look.json", "{\"id\": \"x/look\", \"version\": 1, \"title\": \"查看图片\", \"agent\": true,"
                                       "\"description\": \"向用户展示一张图片。\", \"input\": {}}");
        installMod("looker", "\"provides\": [\"x/look\"]", "Panel {}\n");
        QTRY_VERIFY(item("agentGuide"));
        QTRY_COMPARE(known(), before + 1);
        QTRY_COMPARE(items("guideFunction").size(), before + 1);
        QTest::qWait(50);
        shot("guide-new");
        QTest::keyClick(win_, Qt::Key_Tab);
        QTest::keyClick(win_, Qt::Key_Tab);
        QTest::keyClick(win_, Qt::Key_Return);  // 暂不
        QTRY_VERIFY(!item("agentGuide"));
        QFile f(file);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray text = f.readAll();
        QVERIFY(text.contains("diff.view") && !text.contains("x/look"));
        QVERIFY(QDir(config() + "/mods/looker").removeRecursively() && QFile::remove(config() + "/functions/x/look.json"));
        QVERIFY(QDir(claude).removeRecursively());
        QTRY_VERIFY(!CerdrApi::of(engine_.get())->catalog()->mod("looker"));
        QVERIFY2(problem().isEmpty(), qPrintable(problem()));
    }

    // 写入之前确认：agent 准备修改文件时显示对比。键盘留在终端里；写下的意见交给它；接连几个文件用同一个面板
    void confirm() {
        QTRY_VERIFY(findView());
        CerdrApi::of(engine_.get())->confirm()->set(true);
        QTRY_VERIFY(CerdrApi::of(engine_.get())->confirm()->on());
        const QString shell = current(), place = QFileInfo(dir_.path()).canonicalFilePath() + "/confirm";
        QVERIFY(QDir().mkpath(place));
        const auto put = [&](const QString& name, const QString& text) {
            QFile f(place + '/' + name);
            const QByteArray bytes = text.toUtf8();
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size());
        };
        const auto got = [&](const QString& name) {
            QFile f(place + '/' + name);
            return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
        };
        QString code;
        for (int i = 1; i <= 30; ++i) code += QStringLiteral("int value%1 = %1;\n").arg(i);
        put("main.cpp", code);
        QCOMPARE(QProcess::execute("git", {"init", "-q", place}), 0);
        const auto edit = [&](const QString& name, const QString& file, const QString& from, const QString& to) {
            put(name, QJsonDocument(QJsonObject{{"cwd", place}, {"hook_event_name", "PreToolUse"}, {"permission_mode", "default"}, {"tool_name", from.isEmpty() ? "Write" : "Edit"},
                {"tool_input", from.isEmpty() ? QJsonObject{{"file_path", place + '/' + file}, {"content", to}}
                    : QJsonObject{{"file_path", place + '/' + file}, {"old_string", from}, {"new_string", to}}}}).toJson());
        };
        edit("1", "main.cpp", "int value12 = 12;\n", "int value12 = compute(12);\nint more = 1;\n");
        edit("2", "main.cpp", "int value12 = 12;\n", "int value12 = compute(12);\n");
        edit("3", "notes.md", "", "第一行\n第二行\n");
        edit("4", "other.md", "", "另一个\n");
        // 模拟 agent：报告自己的状态，准备修改时运行 hook。go 文件出现时表示用户在终端里按了 Esc
        put("agent.sh", "say() { printf '\\033]7501;state=%s\\007' $1; }\n"
                        "for i in 1 2 3 4; do say working; [ $i = 4 ] && while [ ! -e next ]; do sleep 0.05; done\n"
                        "\"$CERDR_CLI\" hook < $i > out$i & hook=$!\n"
                        "if [ $i = 3 ]; then while [ ! -e go ]; do sleep 0.05; done; kill $hook; fi\n"
                        "wait; echo end >> out$i; done; say working; read x; say done; read y\n");
        run("cd '" + place + "'; sh agent.sh");
        const QString agent = current();
        const auto panel = [&] {
            for (QQuickItem* i : items("review"))
                if (i->property("confirming").toBool()) return i;
            return static_cast<QQuickItem*>(nullptr);
        };
        const auto in = [&](const QString& name) { return items(name, panel()).value(0); };
        const auto clickIn = [&](const QString& name) { clickOn(in(name)); };
        const auto line = [&](const QString& text) {
            for (QQuickItem* i : items("line", panel()))
                if (i->isVisible() && i->property("row").toMap()["text"] == text) return i;
            return static_cast<QQuickItem*>(nullptr);
        };
        QTRY_VERIFY(panel() && line("int more = 1;"));
        QVERIFY(findView());  // 用户可能正在打字
        QCOMPARE(in("about")->property("text").toString(), "Claude Code 准备修改这个文件");
        QVERIFY(line("int value12 = 12;") && !line("int value1 = 1;"));
        QCOMPARE(items("fileName", panel()).value(0)->property("text").toString(), "main.cpp");
        QVERIFY(in("accept")->isVisible() && in("reject")->isVisible() && !in("submit")->isVisible());
        QVERIFY(item("button-review") && !item("button-review")->property("selected").toBool());
        QVERIFY(in("acceptKeys") && in("acceptKeys")->property("text").toString() == "Ctrl+Shift+Enter 同意");
        QTest::qWait(50);
        shot("confirm");

        // 写下意见以后，只能提交意见
        QQuickItem* const first = panel();
        clickItem(line("int more = 1;"));
        QTRY_VERIFY(in("commentEdit") && in("commentEdit")->hasActiveFocus());
        compose("不需要这一行");
        QTRY_COMPARE(in("submit")->property("text").toString(), "不写入，提交 1 条意见");
        QVERIFY(in("submit")->isVisible() && !in("accept")->isVisible() && !in("reject")->isVisible());
        QTest::qWait(50);
        shot("confirm-comment");
        QTest::qWait(450);  // 刚刚出现时快捷键不算
        QTest::keyClick(win_, Qt::Key_Return, kCtrlShift);
        QTRY_VERIFY(problem().startsWith("已经写了意见"));
        QVERIFY(got("out1").isEmpty());
        clickIn("submit");  // 提示盖住了按钮：这一下只关掉提示，不能同时按下看不见的按钮
        QTRY_VERIFY(problem().isEmpty());
        QTest::qWait(100);
        QVERIFY(got("out1").isEmpty() && in("submit")->isVisible());
        clickIn("submit");
        QTRY_VERIFY(got("out1").contains("end"));
        QVERIFY2(got("out1").contains("deny") && got("out1").contains("修改后的第 13 行 `int more = 1;`：不需要这一行"), qPrintable(got("out1")));

        // 改好再来：同一个面板，不留下前一次的意见
        QTRY_VERIFY(panel() && !panel()->property("idle").toBool() && !line("int more = 1;") && line("int value12 = compute(12);"));
        QCOMPARE(panel(), first);
        QVERIFY(panel()->property("empty").toBool() && in("accept")->isVisible());
        QCOMPARE(workspace(agent)->asks(), "确认文件修改");
        // 快捷键：刚刚出现时不算，用户还没有看清。键盘仍在终端里
        QVERIFY(QMetaObject::invokeMethod(view_, "forceActiveFocus"));
        QTRY_VERIFY(findView());
        QTest::keyClick(win_, Qt::Key_Return, kCtrlShift);
        QTRY_VERIFY(got("out2").contains("end") || !panel()->property("idle").toBool());
        QTest::qWait(450);
        if (!got("out2").contains("end")) QTest::keyClick(win_, Qt::Key_Return, kCtrlShift);
        QTRY_VERIFY(got("out2").contains("end"));
        QVERIFY(findView());
        QVERIFY2(got("out2").contains("\"allow\""), qPrintable(got("out2")));

        // 新建的文件。自己打开的审阅与它互不影响
        QTRY_VERIFY(line("第二行"));
        QCOMPARE(in("about")->property("text").toString(), "Claude Code 准备新建这个文件");
        QTRY_COMPARE(workspace(agent)->project(), place);  // 后台每秒检查一次目录
        click("button-review");
        QTRY_COMPARE(items("review").size(), 2);
        QTRY_VERIFY(item("button-review")->property("selected").toBool());
        QVERIFY(panel() == first && !panel()->property("idle").toBool());
        QTest::qWait(50);
        shot("confirm-both");
        click("button-review");
        QTRY_COMPARE(items("review").size(), 1);
        QVERIFY(panel() == first && !panel()->property("idle").toBool());

        // 在终端里按 Esc：面板留着等下一处
        put("go", "");
        QTRY_VERIFY(got("out3").contains("end"));
        QCOMPARE(got("out3").trimmed(), "end");
        QTRY_VERIFY(panel() && panel()->property("idle").toBool());
        QVERIFY(in("outcome")->isVisible() && in("outcome")->property("text").toString().startsWith("已经取消"));
        QTest::keyClick(win_, Qt::Key_Return, kCtrlShift);
        QTRY_COMPARE(problem(), "没有等你确认的文件修改");
        QTest::qWait(50);
        shot("confirm-idle");
        click("notice");  // 它盖住了面板下面的按钮
        QTRY_VERIFY(problem().isEmpty());

        // 换用另一个 mod
        for (const char* name : {"Main.qml", "mod.json", "diff.js", "columns.svg"}) {
            QFile f(QStringLiteral(CERDR_EXAMPLES "/mods/side-by-side/") + name);
            QVERIFY(f.open(QIODevice::ReadOnly));
            write(QStringLiteral("mods/side-by-side/") + name, QString::fromUtf8(f.readAll()));
        }
        QTRY_VERIFY(item("use-side-by-side") && item("use-side-by-side")->isVisible());
        put("next", "");
        QTRY_VERIFY(panel() && line("另一个"));
        click("use-side-by-side");
        QTRY_VERIFY(item("sideBySide") && item("columns")->property("count").toInt() == 3);
        QTest::qWait(50);
        shot("confirm-side-by-side");
        click("done");
        QTRY_VERIFY(got("out4").contains("end"));
        QVERIFY2(got("out4").contains("\"allow\""), qPrintable(got("out4")));
        QVERIFY(item("sideBySide"));

        // agent 停下来以后收回面板，键盘回到终端
        CerdrApi::of(engine_.get())->link()->send({{"t", "term.text"}, {"term", info(agent)->address()}, {"text", "\r"}});
        QTRY_VERIFY(!item("sideBySide"));
        QTRY_VERIFY(findView());
        QVERIFY(QDir(config() + "/mods/side-by-side").removeRecursively());
        QTRY_VERIFY(!CerdrApi::of(engine_.get())->catalog()->mod("side-by-side"));
        workspaces_->closeNow(workspace(agent));
        QTRY_COMPARE(current(), shell);
        QTRY_VERIFY(findView());
    }

    // 没有可以审阅的内容时直接告诉 agent；mod 不能用时不让它一直等
    void reviewNotPossible() {
        QTRY_VERIFY(findView());
        const auto call = [&](const QStringList& args, const QString& function = "diff.view") {
            QProcess p;
            p.start(QCoreApplication::applicationDirPath() + "/cerdr", QStringList{"call", function, "--wait"} + args);
            QEventLoop loop;
            connect(&p, &QProcess::finished, &loop, &QEventLoop::quit);
            QTimer::singleShot(8000, &loop, &QEventLoop::quit);
            loop.exec();
            return QString::fromUtf8(p.readAllStandardOutput() + p.readAllStandardError());
        };
        const QString repo = QFileInfo(dir_.path()).canonicalFilePath() + "/empty";
        QDir().mkpath(repo);
        QVERIFY(call({"--repo", repo}).contains("不在 git 仓库中"));
        QCOMPARE(QProcess::execute("git", {"init", "-q", repo}), 0);
        QVERIFY(call({"--repo", repo}).contains("没有改动"));
        QVERIFY(call({"--repo", repo, "--base", "nothing"}).contains("没有版本 nothing"));
        QTRY_VERIFY(!item("review"));

        // 还没有任何提交的仓库
        QFile f(repo + "/a.txt");
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write("内容\n") > 0);
        f.close();
        openPanel({{"function", "diff.view"}, {"input", QJsonObject{{"repo", repo}}}});
        QTRY_VERIFY(item("about") && textOf("about").startsWith("1 个文件"));
        click("button-review");
        QTRY_VERIFY(!item("review"));

        // 工具栏按钮：在子目录中时审阅整个仓库，不在仓库中时说明原因
        QTRY_VERIFY(findView());
        const QString shell = current();
        QVERIFY(QDir().mkpath(repo + "/sub"));
        type("cd '" + repo + "/sub'");
        QTRY_COMPARE(info(shell)->repo(), repo);
        click("button-review");
        QTRY_VERIFY(item("review"));
        QCOMPARE(item("review")->property("input").toMap()["repo"].toString(), repo);
        QTRY_VERIFY(textOf("about").startsWith("1 个文件"));
        click("button-review");
        QTRY_VERIFY(!item("review"));
        QTRY_VERIFY(findView());
        type("cd /usr");
        QTRY_COMPARE(info(shell)->repo(), QString());
        click("button-review");
        QTRY_VERIFY(problem().contains("不在 git 仓库中"));
        QTRY_VERIFY(!item("review"));
        win_->setProperty("problem", "");

        installMod("broken", "\"provides\": [\"diff.view\"]", "Panel { nothing: 1 }\n");
        QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod("broken"));
        const QString only = call({"--repo", repo, "--with", "broken", "--base", "nothing"});
        QVERIFY2(only.contains("没有版本 nothing"), qPrintable(only));  // 改用自带的
        // 没有别的 mod 可以代替时，告诉调用者原因
        write("functions/x/only.json", "{\"id\": \"x/only\", \"version\": 1, \"title\": \"只有一个\", \"description\": \"测试\", "
                                       "\"input\": {}, \"output\": {}}");
        installMod("broken", "\"provides\": [\"x/only\"]", "Panel { nothing: 1 }\n");
        const Catalog* catalog = CerdrApi::of(engine_.get())->catalog();
        QTRY_VERIFY(catalog->function("x/only") && catalog->function("x/only")->providers == QStringList{"broken"});
        const QString failed = call({}, "x/only");
        QVERIFY2(failed.contains("\"failed\"") && failed.contains("nothing"), qPrintable(failed));
        QVERIFY(QFile::remove(config() + "/functions/x/only.json"));
        QVERIFY(QDir(config() + "/mods/broken").removeRecursively());
        QTRY_VERIFY(!CerdrApi::of(engine_.get())->catalog()->mod("broken"));
        win_->setProperty("problem", "");
    }
};

CERDR_TEST_MAIN(ReviewTest)
#include "review_test.moc"
