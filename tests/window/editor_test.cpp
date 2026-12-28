// 自带的代码编辑器：打开、修改、保存，几个文件的标签页，文件在别处改过，没有保存的内容，agent 请用户修改。
// 网页中的内容用 ask 执行 JS 取得，用户的操作用鼠标和键盘。
#include <QClipboard>
#include <QJsonArray>
#include <QJsonObject>
#include <QQmlContext>
#include <QQmlExpression>

#include "window_test.h"

// 接收网页中 JS 的结果
class Answer : public QObject {
    Q_OBJECT
public:
    QVariant value;
    bool got = false;
    Q_INVOKABLE void set(const QVariant& v) {
        value = v;
        got = true;
    }
};

class EditorTest : public WindowTest {
    Q_OBJECT
    QString folder_;
    bool silent_ = false;  // 网页上一次没有应答

    QQuickItem* editor() const { return item("editor"); }
    QString title() const { return editor() ? editor()->property("title").toString() : "没有编辑器"; }
    QString notice() const {
        QQuickItem* n = editor() ? item("editorNotice") : nullptr;
        return n && n->isVisible() ? textOf("editorNotice") : QString();
    }
    QStringList tabs() const {
        QStringList names;
        for (QQuickItem* i : allItems(editor()))
            if (i->isVisible() && i->objectName().startsWith("editorTab-")) names.append(i->objectName().mid(10));
        return names;
    }
    // 在编辑器的网页中执行，返回结果
    QVariant ask(const QString& code) {
        if (!editor() || !editor()->property("ready").toBool()) return "还没有准备好";
        Answer answer;
        QQmlContext context(qmlContext(editor()));
        context.setContextProperty("answer", &answer);
        context.setContextProperty("code", code);
        QQmlExpression run(&context, editor(), "web.runJavaScript(code, r => answer.set(r))");
        run.evaluate();
        if (run.hasError()) return run.error().toString();
        // 有一次没有应答以后不再久等，否则反复询问时迟迟不结束
        for (int i = 0; i < (silent_ ? 5 : 300) && !answer.got; ++i) QTest::qWait(10);
        if (!answer.got && !silent_) {
            const QString pid = item("editorPage")->property("renderProcessPid").toString();
            QProcess p;
            p.start("ps", {"-o", "pid,stat,pcpu,etimes,time,wchan:24", "-p", pid});
            p.waitForFinished();
            qWarning().noquote() << "网页没有应答：" << code.left(60) << pid << p.readAll();
        }
        silent_ = !answer.got;
        return answer.got ? answer.value : QVariant("没有应答");
    }
    QString shown() { return ask("editor && editor.getModel() ? editor.getValue() : ''").toString(); }
    int line() { return ask("editor && editor.getModel() ? editor.getPosition().lineNumber : 0").toInt(); }

    QString path(const QString& name) const { return folder_ + "/" + name; }
    void put(const QString& name, const QByteArray& content) const {
        QDir().mkpath(QFileInfo(path(name)).path());
        QFile f(path(name));
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write(content) == content.size());
    }
    QByteArray content(const QString& name) const {
        QFile f(path(name));
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("没有这个文件");
    }
    void open(const QString& name, int line = 0) {
        QVariantMap input{{"file", path(name)}};
        if (line) input["line"] = line;
        CerdrApi::of(engine_.get())->call("text.edit", input);
    }
    int length() { return ask("editor.getModel().getValueLength()").toInt(); }
    // 在编辑器开头输入，与用户一样先点击它。按键和 ask 不是同一条路，机器忙时后面的 ask 可能先生效，
    // 因此等文字出现以后才返回
    void write(const QString& keys, bool readOnly = false) {
        click("editorPage");
        QTest::qWait(50);
        ask("editor.setPosition({ lineNumber: 1, column: 1 }); 1");
        const int before = length();
        for (QChar c : keys) QTest::keyClick(win_, c.toLatin1());
        if (!readOnly) QTRY_COMPARE(length(), before + keys.size());
    }
    void resume() {  // 让终端里等着的命令继续
        findView();
        view_->forceActiveFocus();
        type("");
    }
    void save() { QTest::keyClick(win_, Qt::Key_S, Qt::ControlModifier); }

private slots:
    void init() {
        folder_ = QFileInfo(dir_.path()).canonicalFilePath() + "/files-" + QTest::currentTestFunction();
        QVERIFY(QDir().mkpath(folder_));
        if (!engine_) openWindow();
        QTRY_VERIFY(findView());
    }
    void cleanup() {  // 每一项从没有编辑器开始
        if (!editor()) return;
        QMetaObject::invokeMethod(editor(), "close");
        QTRY_VERIFY(!editor());
    }

    // 按住 Ctrl 点击终端里的文件名，转到那一行；修改以后按 Ctrl+S 保存
    void openEditAndSave() {
        QByteArray text = "// 说明\n#include <string>\n";
        for (int i = 3; i <= 200; ++i) text += "int value" + QByteArray::number(i) + " = 42;  // 注释\n";
        put("src/a.cpp", text);
        type("cd " + folder_ + " && clear && echo src/a.cpp:120");
        QTRY_COMPARE(info(current())->cwd(), folder_);
        QTRY_VERIFY(view_->plainText().startsWith("src/a.cpp:120"));
        clickLink(3, 0);
        QTRY_COMPARE_WITH_TIMEOUT(line(), 120, 10000);
        QVERIFY(shown().contains("value200"));
        QTRY_COMPARE(title(), "src/a.cpp");
        QCOMPARE(tabs(), QStringList());
        QVERIFY(!editor()->property("dirty").toBool());
        QTest::qWait(400);
        shot("editor");

        write("xy");
        QTRY_COMPARE(title(), "● src/a.cpp");
        QVERIFY(editor()->property("dirty").toBool());
        QCOMPARE(content("src/a.cpp"), text);
        save();
        QTRY_COMPARE(content("src/a.cpp"), "xy" + text);
        QTRY_COMPARE(title(), "src/a.cpp");
        // 撤销以后与文件不同，也是没有保存的修改
        QTest::keyClick(win_, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(title(), "● src/a.cpp");
        QTest::keyClick(win_, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(title(), "src/a.cpp");

        // 移到别处以后，再次点击同样的位置
        ask("editor.setPosition({ lineNumber: 1, column: 1 }); 1");
        clickLink(3, 0);
        QTRY_COMPARE(line(), 120);
        QCOMPARE(problem(), QString());
        // 焦点在编辑器中时，cerdr 的快捷键仍然有效。没有没保存的修改，因此不询问
        click("editorPage");
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTRY_VERIFY(!editor());
        QTRY_VERIFY(findView());
    }

    // 保存时不改变换行符、BOM 和其它没有动过的内容
    void keepsBytes() {
        const QList<QByteArray> all{"a\r\nb\r\n", "\xEF\xBB\xBFx\n", "没有换行", "", "\xE2\x80\xA8 😀 \x7F\x1B[0m\t\n", "一\n\n\n"};
        for (int i = 0; i < all.size(); ++i) {
            const QString name = QStringLiteral("%1.txt").arg(i);
            put(name, all[i]);
            open(name);
            QTRY_COMPARE_WITH_TIMEOUT(title().section('/', -1), name, 10000);
            QTRY_VERIFY(ask("editor && editor.getModel() && editor.getModel().uri.path").toString().endsWith(name));
            write("z");
            QTRY_VERIFY(title().startsWith("●"));
            save();
            const QByteArray bom = all[i].startsWith("\xEF\xBB\xBF") ? all[i].left(3) : QByteArray();
            QTRY_COMPARE(content(name), bom + "z" + all[i].mid(bom.size()));
            QCOMPARE(notice(), QString());
        }
        QCOMPARE(tabs().size(), all.size());
        put("mixed.txt", "a\r\nb\n");
        open("mixed.txt");
        QTRY_VERIFY2(notice().contains("几种换行符"), qPrintable(notice()));
        click("editorChoice-0");
        QTRY_COMPARE(notice(), QString());
        // 很大的文件
        const QByteArray big = QByteArray("中文和 ascii\n").repeated(230000);
        put("big.txt", big);
        open("big.txt");
        QTRY_VERIFY_WITH_TIMEOUT(ask("editor.getModel().getLineCount()").toInt() == 230001, 10000);
        write("z");
        QTRY_VERIFY(title().startsWith("●"));
        save();
        QTRY_VERIFY_WITH_TIMEOUT(content("big.txt") == "z" + big, 10000);
        // 打不开的说明原因，不影响已经打开的
        put("image", QByteArray("\x89PNG\0\0", 6));
        open("image");
        QTRY_VERIFY2(notice().contains("不是 UTF-8"), qPrintable(notice()));
        QVERIFY(title().endsWith("big.txt"));
    }

    void withoutFile() {
        openPanel({{"mod", "editor"}});
        QTRY_VERIFY(editor());
        QTRY_VERIFY(textOf("editorHint").contains("按住 Ctrl"));
        shot("editor-empty");
        open("none.txt");
        QTRY_VERIFY2(textOf("editorHint").contains("没有这个文件"), qPrintable(textOf("editorHint")));
    }

    // 文件在别处改过：不覆盖，由用户决定
    void changedElsewhere() {
        put("a.txt", "一\n二\n");
        open("a.txt");
        QTRY_COMPARE_WITH_TIMEOUT(shown(), "一\n二\n", 10000);
        // 自己没有修改：再次打开时显示新的内容
        put("a.txt", "一\n二\n三\n");
        open("a.txt", 3);
        QTRY_COMPARE(shown(), "一\n二\n三\n");
        QTRY_COMPARE(line(), 3);
        QCOMPARE(notice(), QString());

        // 换行符也用新的
        put("a.txt", "一\r\n二\r\n三\r\n");
        open("a.txt");
        QTRY_COMPARE(shown(), "一\r\n二\r\n三\r\n");
        put("a.txt", "一\n二\n三\n");
        open("a.txt");
        QTRY_COMPARE(shown(), "一\n二\n三\n");

        write("mine");
        QTRY_VERIFY(title().startsWith("●"));
        put("a.txt", "一\n二\n三\n别人的\n");
        save();
        QTRY_VERIFY2(notice().contains("在别处改过"), qPrintable(notice()));
        QTRY_VERIFY(item("editorChoice-2"));
        shot("editor-changed");
        QCOMPARE(content("a.txt"), "一\n二\n三\n别人的\n");
        // 使用新的内容，撤销后回到自己的
        click("editorChoice-1");
        QTRY_COMPARE(shown(), "一\n二\n三\n别人的\n");
        QTRY_COMPARE(notice(), QString());
        QTRY_VERIFY(!title().startsWith("●"));
        click("editorPage");
        QTest::keyClick(win_, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(shown(), "mine一\n二\n三\n");
        QTRY_VERIFY(title().startsWith("●"));
        // 这时保存的是看过新内容以后的决定
        save();
        QTRY_COMPARE(content("a.txt"), "mine一\n二\n三\n");

        write("2");
        QTRY_VERIFY(title().startsWith("●"));
        put("a.txt", "又改了\n");
        save();
        QTRY_VERIFY(notice().contains("在别处改过") && item("editorChoice-2"));
        click("editorChoice-2");
        QTRY_COMPARE(content("a.txt"), "2mine一\n二\n三\n");
        QTRY_COMPARE(notice(), QString());

        // 删除以后保存
        write("3");
        QTRY_VERIFY(title().startsWith("●"));
        QVERIFY(QFile::remove(path("a.txt")));
        save();
        QTRY_VERIFY2(notice().contains("已经不在了"), qPrintable(notice()));
        QVERIFY(!QFile::exists(path("a.txt")));
        click("editorChoice-0");
        QTRY_COMPARE(content("a.txt"), "32mine一\n二\n三\n");
        QTRY_VERIFY(!title().startsWith("●"));

        // 不能写入
        QFile::setPermissions(path("a.txt"), QFile::ReadOwner);
        write("4");
        QTRY_VERIFY(title().startsWith("●"));
        save();
        QTRY_VERIFY2(notice().contains("无法写入"), qPrintable(notice()));
        put("b.txt", "只读\n");
        QFile::setPermissions(path("b.txt"), QFile::ReadOwner);
        open("b.txt");
        QTRY_VERIFY2(title().endsWith("（只读）"), qPrintable(title()));
        write("5", true);
        QTest::qWait(100);
        QCOMPARE(shown(), "只读\n");
    }

    // 没有自己的修改时，自动显示别处改过的内容，正在看的地方不动
    void followsTheFile() {
        QByteArrayList lines;
        for (int i = 1; i <= 300; ++i) lines.append("line " + QByteArray::number(i));
        const auto text = [&] { return lines.join('\n') + "\n"; };
        put("a.txt", text());
        put("b.txt", "b\n");
        open("b.txt");
        QTRY_COMPARE_WITH_TIMEOUT(shown(), "b\n", 10000);
        open("a.txt", 150);
        QTRY_COMPARE(line(), 150);
        const QString top = "editor.getModel().getLineContent(editor.getVisibleRanges()[0].startLineNumber)";
        QTest::qWait(300);
        const QString first = ask(top).toString();
        QVERIFY2(first.startsWith("line 1"), qPrintable(first));
        // 上面、光标所在的行和下面各有改动
        lines.insert(3, "new\nnew\nnew");
        lines[151] = "// " + lines[151];
        lines.append("end");
        put("a.txt", text());
        QTRY_COMPARE(shown(), QString(text()));
        QCOMPARE(ask("editor.getModel().getLineContent(editor.getPosition().lineNumber)").toString(), "line 150");
        QCOMPARE(ask(top).toString(), first);
        QCOMPARE(title(), path("a.txt"));
        QCOMPARE(notice(), QString());
        // 看不见的标签页也一样，切换以后就是新的。大小和修改时间都不变也能发现
        const QDateTime time = QFileInfo(path("b.txt")).lastModified();
        put("b.txt", "c\n");
        QFile b(path("b.txt"));
        QVERIFY(b.open(QIODevice::ReadWrite) && b.setFileTime(time, QFileDevice::FileModificationTime));
        b.close();
        QTRY_VERIFY(ask("files.get('" + path("b.txt") + "').model.getValue()").toString() == "c\n");

        // 有自己的修改时只说明。又改回来，说明就消失
        const QByteArray before = text();
        write("mine");
        put("a.txt", "别人的\n");
        QTRY_VERIFY2(notice().contains("你的修改还没有保存"), qPrintable(notice()));
        QVERIFY(shown().startsWith("mineline 1\n"));
        put("a.txt", before);
        QTRY_COMPARE(notice(), QString());
        QVERIFY(title().startsWith("●"));
        // 别处改成了与自己相同的，就不再是没有保存的
        put("a.txt", "mine" + before);
        QTRY_COMPARE(title(), path("a.txt"));
        QCOMPARE(notice(), QString());

        // 删除后说明，重新出现后显示新的
        QVERIFY(QFile::remove(path("a.txt")));
        QTRY_VERIFY2(notice().contains("已经不在了"), qPrintable(notice()));
        QVERIFY(shown().startsWith("mineline 1\n"));
        put("a.txt", "又有了\n");
        QTRY_COMPARE(shown(), "又有了\n");
        QTRY_COMPARE(notice(), QString());

        // 看不见时不查看，再看见时立即补上
        const QString here = current();
        run("cat");
        QTRY_VERIFY(!editor() || !editor()->isVisible());
        put("a.txt", "离开以后\n");
        QTest::qWait(1200);
        workspace(here)->select();
        QTRY_VERIFY(editor() && editor()->isVisible());
        QTRY_COMPARE(shown(), "离开以后\n");
        QCOMPARE(problem(), QString());
    }

    // 与别处的内容对比，可以直接修改，然后选用一份
    void comparesWithTheFile() {
        const QString theirs = "comparison ? comparison.original.getValue() : ''", mine = "comparison ? comparison.editor.getModifiedEditor().getValue() : ''";
        const auto start = [&](const QByteArray& other) {
            put("a.txt", other);
            QTRY_VERIFY2(notice().contains("在别处改过") && item("editorChoice-2"), qPrintable(notice()));
            click("editorChoice-0");
            QTRY_COMPARE(ask(theirs).toString(), QString(other));
            QTRY_VERIFY(notice().contains("红色只在别处"));
        };
        QByteArray text;
        for (int i = 1; i <= 60; ++i) text += "line " + QByteArray::number(i) + "\n";
        put("a.txt", text);
        open("a.txt");
        QTRY_COMPARE_WITH_TIMEOUT(shown(), QString(text), 10000);
        write("mine");
        QTRY_VERIFY(title().startsWith("●"));
        QByteArray other = text;
        other.replace("line 40\n", "line 40 改过\n新的一行\n");
        start(other);
        QTRY_VERIFY(ask("(comparison.editor.getLineChanges() || []).length").toInt() == 2);
        QTest::qWait(400);
        shot("editor-compare");
        // 对比时别处又有改动，左边随着变化
        other += "end\n";
        put("a.txt", other);
        QTRY_COMPARE(ask(theirs).toString(), QString(other));
        // 在对比中修改，按 Ctrl+S 保存自己的
        click("editorPage");
        ask("comparison.editor.getModifiedEditor().setPosition({ lineNumber: 1, column: 1 }); comparison.editor.getModifiedEditor().focus(); 1");
        QTest::keyClick(win_, 'z');
        QTRY_VERIFY(ask(mine).toString().startsWith("zmineline 1\n"));
        save();
        QTRY_COMPARE(content("a.txt"), "zmine" + text);
        QTRY_COMPARE(notice(), QString());
        QTRY_COMPARE(ask("comparison === null").toBool(), true);
        QTRY_COMPARE(title(), path("a.txt"));
        QTest::keyClick(win_, 'y');  // 键盘回到普通的编辑器
        QTRY_VERIFY(title().startsWith("●"));
        QTRY_VERIFY(shown().contains('y'));

        // 退出对比，什么都不改变；切换到别的标签页也会退出
        start("别人的\n");
        click("editorChoice-2");
        QTRY_COMPARE(ask("comparison === null").toBool(), true);
        QVERIFY(notice().contains("在别处改过"));
        QCOMPARE(content("a.txt"), "别人的\n");
        QVERIFY(title().startsWith("●"));
        click("editorChoice-0");
        QTRY_COMPARE(ask(theirs).toString(), "别人的\n");
        put("b.txt", "b\n");
        open("b.txt");
        QTRY_COMPARE(shown(), "b\n");
        QCOMPARE(ask("comparison === null").toBool(), true);
        open("a.txt");
        QTRY_VERIFY(shown().contains("mine"));

        // 使用别处的
        start("别人的 2\n");
        click("editorChoice-1");
        QTRY_COMPARE(shown(), "别人的 2\n");
        QTRY_COMPARE(notice(), QString());
        QTRY_COMPARE(title(), path("a.txt"));
        QCOMPARE(ask("comparison === null").toBool(), true);
        QCOMPARE(problem(), QString());
    }

    // 一段时间看不见以后释放内存，再看见时恢复原来的样子
    void releasesMemory() {
        QByteArray text;
        for (int i = 1; i <= 200; ++i) text += "line " + QByteArray::number(i) + "\n";
        put("a.txt", text);
        put("b.txt", "b\n");
        open("b.txt");
        QTRY_COMPARE_WITH_TIMEOUT(shown(), "b\n", 10000);
        open("a.txt", 120);
        QTRY_COMPARE(line(), 120);
        QTest::qWait(500);
        const QString here = current();
        QPointer<QQuickItem> hidden = editor();
        const auto ready = [&] { return hidden && hidden->property("ready").toBool(); };
        hidden->setProperty("releaseAfter", 200);
        run("cat");
        const QString other = current();
        QTRY_VERIFY(!ready());
        QTest::qWait(300);
        put("b.txt", "期间改过\n");
        workspace(here)->select();
        QTRY_VERIFY_WITH_TIMEOUT(ready(), 10000);
        QTRY_COMPARE(line(), 120);
        QCOMPARE(shown(), QString(text));
        QCOMPARE(tabs(), QStringList({"b.txt", "a.txt"}));
        QCOMPARE(ask("files.get('" + path("b.txt") + "').model.getValue()").toString(), "期间改过\n");
        write("ok");
        QTRY_COMPARE(title(), "● " + path("a.txt"));

        // 有没保存的修改时不释放，因此还能撤销
        workspace(other)->select();
        QTRY_VERIFY(findView());
        QTest::qWait(600);
        QVERIFY(ready());
        workspace(here)->select();
        QTRY_VERIFY(hidden->isVisible());
        save();
        QTRY_COMPARE(title(), path("a.txt"));

        // 释放以后 agent 打开其中的文件：再看见时在那一行
        workspace(other)->select();
        QTRY_VERIFY(!ready());
        QString error = "没有应答";
        CerdrApi::of(engine_.get())->link()->request("panel.open",
            {{"workspace", here}, {"mod", "editor"}, {"input", QJsonObject{{"file", path("a.txt")}, {"line", 33}}}},
            [&](const QJsonObject&, const QString& e) { error = e; });
        QTRY_COMPARE(error, QString());
        workspace(here)->select();
        QTRY_VERIFY_WITH_TIMEOUT(ready(), 10000);
        QTRY_COMPARE(line(), 33);
        QCOMPARE(problem(), QString());
    }

    void severalFiles() {
        put("one/x.txt", "1\n");
        put("two/x.txt", "2\n");
        put("y.txt", "3\n4\n5\n");
        open("one/x.txt");
        QTRY_COMPARE_WITH_TIMEOUT(shown(), "1\n", 10000);
        open("two/x.txt");
        QTRY_COMPARE(shown(), "2\n");
        open("y.txt", 2);
        QTRY_COMPARE(shown(), "3\n4\n5\n");
        QCOMPARE(tabs(), QStringList({"x.txt", "x.txt", "y.txt"}));
        QTRY_COMPARE(line(), 2);
        write("m");
        QTRY_VERIFY(title().startsWith("●"));
        QTest::qWait(200);
        shot("editor-tabs");
        // 切换以后位置和修改都还在
        QTest::mouseClick(win_, Qt::LeftButton, {}, items("editorTab-x.txt", editor())[1]->mapToScene({20, 12}).toPoint());
        QTRY_COMPARE(shown(), "2\n");
        QTRY_VERIFY(title().endsWith("two/x.txt"));
        click("editorPage");
        QTest::keyClick(win_, Qt::Key_PageDown, Qt::ControlModifier);
        QTRY_COMPARE(shown(), "m3\n4\n5\n");
        QTest::keyClick(win_, Qt::Key_PageUp, Qt::ControlModifier);
        QTRY_COMPARE(shown(), "2\n");

        // 关闭没有修改的直接关，有修改的先问
        QTest::keyClick(win_, Qt::Key_W, Qt::ControlModifier);
        QTRY_COMPARE(tabs(), QStringList({"x.txt", "y.txt"}));
        QTRY_COMPARE(shown(), "m3\n4\n5\n");
        QTest::keyClick(win_, Qt::Key_W, Qt::ControlModifier);
        QTRY_VERIFY2(notice().contains("还没有保存"), qPrintable(notice()));
        QTRY_VERIFY(item("editorChoice-2"));
        shot("editor-closing");
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_COMPARE(notice(), QString());
        QCOMPARE(tabs().size(), 2);
        QTest::keyClick(win_, 'n');  // 键盘回到编辑器
        QTRY_VERIFY(shown().contains('n'));
        win_->grabWindow();
        click("editorTabClose-y.txt");
        QTRY_VERIFY(notice().contains("还没有保存"));
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(content("y.txt").contains('m'));
        QTRY_COMPARE(shown(), "1\n");
        QCOMPARE(tabs(), QStringList());
        // 关闭最后一个，面板也关闭
        click("editorPage");
        QTest::keyClick(win_, Qt::Key_W, Qt::ControlModifier);
        QTRY_VERIFY(!editor());
        QTRY_VERIFY(findView());
    }

    // 没有保存的内容在重新打开窗口以后还在，网页意外结束以后也是
    void unsavedSurvives() {
        put("a.txt", "一\n二\n三\n");
        put("b.txt", "b\n");
        open("b.txt");
        QTRY_COMPARE_WITH_TIMEOUT(shown(), "b\n", 10000);
        open("a.txt");
        QTRY_COMPARE(shown(), "一\n二\n三\n");
        write("mine");
        ask("editor.setPosition({ lineNumber: 3, column: 2 }); 1");
        QTest::qWait(900);
        // 关闭面板之前先问
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTRY_VERIFY2(question().contains("“a.txt”有还没有保存的修改"), qPrintable(question()));
        QTest::keyClick(win_, Qt::Key_Escape);

        engine_.reset();
        openWindow();
        QTRY_COMPARE_WITH_TIMEOUT(shown(), "mine一\n二\n三\n", 10000);
        QCOMPARE(tabs(), QStringList({"b.txt", "a.txt"}));
        QVERIFY(title().startsWith("●"));
        QCOMPARE(line(), 3);
        QCOMPARE(content("a.txt"), "一\n二\n三\n");
        QCOMPARE(notice(), QString());
        click("editorPage");
        QTest::keyClick(win_, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(shown(), "一\n二\n三\n");
        QTest::keyClick(win_, Qt::Key_Z, kCtrlShift);
        QTRY_COMPARE(shown(), "mine一\n二\n三\n");
        QTest::qWait(900);

        // 窗口关着时文件改过，agent 又请用户打开另一个
        engine_.reset();
        put("a.txt", "别人的\n");
        openWindow();
        QTRY_COMPARE_WITH_TIMEOUT(shown(), "mine一\n二\n三\n", 10000);
        QTRY_VERIFY2(notice().contains("在别处改过"), qPrintable(notice()));
        QCOMPARE(content("a.txt"), "别人的\n");

        // 网页的进程意外结束
        QTest::qWait(300);
        const QString kill = "for p in $(pgrep -P %1); do for q in $p $(pgrep -P $p); do for r in $q $(pgrep -P $q); do "
                             "grep -q type=renderer /proc/$r/cmdline && kill -9 $r; done; done; done; true";
        QProcess::execute("sh", {"-c", kill.arg(QCoreApplication::applicationPid())});
        QTRY_VERIFY(!editor()->property("ready").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(editor()->property("ready").toBool(), 10000);
        QTRY_COMPARE(shown(), "mine一\n二\n三\n");
        // 恢复以后可以保存
        QTRY_VERIFY(notice().contains("在别处改过") && item("editorChoice-2"));
        click("editorChoice-2");
        QTRY_COMPARE(content("a.txt"), "mine一\n二\n三\n");
        QTRY_COMPARE(title().left(1) == "●", false);
        QCOMPARE(problem(), QString());
    }

    // agent 请用户修改一个文件，等用户改完
    void forAnAgent() {
        put("a.txt", "一\n");
        put("b.txt", "b\n");
        put("c.txt", "c\n");
        run("cd '" + folder_ + "'; for f in a b c; do cerdr call text.edit --file $f.txt --line 1 --wait > out-$f; echo $? > code-$f; "
            "read x; done; cerdr call text.edit --file none --wait > out-none 2>&1; echo $? > code-none; cat");
        QTRY_COMPARE_WITH_TIMEOUT(shown(), "一\n", 10000);
        QTRY_VERIFY(item("editorRequest")->isVisible());
        QVERIFY(!item("editorSaveAndFinish") || !item("editorSaveAndFinish")->isVisible());
        write("q");
        QTRY_VERIFY(item("editorSaveAndFinish") && item("editorSaveAndFinish")->isVisible());
        QTest::qWait(100);
        shot("editor-request");
        click("editorSaveAndFinish");
        QTRY_COMPARE(content("a.txt"), "q一\n");
        QTRY_VERIFY(!editor());
        QTRY_COMPARE(content("code-a"), "0\n");
        QVERIFY2(content("out-a").contains("\"saved\": true"), content("out-a"));

        // 用户自己也打开了文件：完成以后面板留着，只关闭 agent 的
        open("c.txt");
        QTRY_COMPARE_WITH_TIMEOUT(shown(), "c\n", 10000);
        resume();
        QTRY_COMPARE(shown(), "b\n");
        QTRY_COMPARE(tabs(), QStringList({"c.txt", "b.txt"}));
        QTRY_VERIFY(item("editorFinish"));
        QTest::qWait(100);
        click("editorFinish");
        QTRY_COMPARE(content("code-b"), "0\n");
        QVERIFY2(content("out-b").contains("\"saved\": false"), content("out-b"));
        QTRY_COMPARE(tabs(), QStringList());
        QCOMPARE(shown(), "c\n");
        QCOMPARE(problem(), QString());

        // agent 要的就是用户打开的那一个：也留着
        resume();
        QTRY_VERIFY(item("editorFinish") && item("editorFinish")->isVisible());
        QTest::qWait(100);
        click("editorFinish");
        QTRY_COMPARE(content("code-c"), "0\n");
        QTest::qWait(200);
        QVERIFY(editor());
        QCOMPARE(shown(), "c\n");
        QVERIFY(!item("editorRequest")->isVisible());
        QCOMPARE(problem(), QString());
        // 没有的文件：告诉 agent
        resume();
        QTRY_VERIFY2(content("out-none").contains("没有这个文件"), content("out-none"));
        QCOMPARE(content("code-none").trimmed().isEmpty() || content("code-none") == "0\n", false);
    }
};

CERDR_TEST_MAIN(EditorTest)
#include "editor_test.moc"
