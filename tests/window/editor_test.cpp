// 自带的代码编辑器：打开、修改、保存，几个文件的标签页，文件在别处改过，没有保存的内容，agent 请用户修改。
// 网页中的内容用 ask 执行 JS 取得，用户的操作用鼠标和键盘。
#include <QClipboard>
#include <QDesktopServices>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QMimeData>
#include <csignal>

#include "window_test.h"

class EditorTest : public WindowTest {
    Q_OBJECT
    QString folder_;
    QUrl opened_;          // 最近一次交给浏览器的网址

    QQuickItem* editor() const { return item("editor"); }
    QString title() const { return editor() ? editor()->property("title").toString() : "没有编辑器"; }
    QString notice() const {
        QQuickItem* n = editor() ? item("noticeText") : nullptr;
        return n && n->isVisible() ? textOf("noticeText") : QString();
    }
    QStringList tabs() const {
        QStringList names;
        for (QQuickItem* i : allItems(editor()))
            if (i->isVisible() && i->objectName().startsWith("editorTab-")) names.append(i->objectName().mid(10));
        return names;
    }
    // 在编辑器的网页中执行，返回结果
    QVariant ask(const QString& code) { return editor() ? askPage("editorPage", code) : "没有编辑器"; }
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

    // ---- 预览 ----
    bool reading() { return ask("!document.getElementById('reader').hidden").toString() == "true"; }
    int count(const QString& what) { return ask("document.querySelectorAll('#reader " + what + "').length").toInt(); }
    QString words(const QString& what) { return ask("document.querySelector('#reader " + what + "')?.textContent ?? '没有'").toString().trimmed(); }
    // 用鼠标点击预览中的一处
    void clickIn(const QString& what) {
        const QVariantList at = ask("(() => { const r = document.querySelector('#reader " + what +
                                    "').getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2] })()").toList();
        QCOMPARE(at.size(), 2);
        QTest::mouseClick(win_, Qt::LeftButton, Qt::NoModifier,
                          item("editorPage")->mapToScene({at[0].toDouble(), at[1].toDouble()}).toPoint());
    }
    // 源文件的这一行现在离预览的上边多少像素
    int offset(int line) {
        return ask(QStringLiteral("(() => { const n = document.querySelector('#reader [data-line=\"%1\"]');"
                                  "return n ? n.getBoundingClientRect().top - document.getElementById('reader').getBoundingClientRect().top : -9999 })()")
                       .arg(line)).toInt();
    }

public slots:
    void openedUrl(const QUrl& url) { opened_ = url; }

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

    // 点击 .md 时显示排好的文档。其中的脚本不运行，网上的图片不下载
    void previewMarkdown() {
        QImage picture(80, 40, QImage::Format_RGB32);
        picture.fill(QColor("#e53935"));
        QVERIFY(QDir().mkpath(path("docs/images")) && picture.save(path("docs/images/红 1.png")));
        put("docs/b.md", "# 另一个\n");
        put("docs/a.md",
            "---\nname: 示例\n---\n# 标题 One\n\n正文有 **重点**、`code` 和 [别的文档](b.md)，还有 [网址](https://example.com/x)、[跳转](#标题-one)。README.md\n\n"
            "| 名称 | 数量 |\n|---|--:|\n| 苹果 | 3 |\n\n- [ ] 没做\n- [x] 做完\n\n> 引用一句\n\n"
            "```cpp\nint main() { return 42; }  // 注释\n```\n\n"
            "```mermaid\nflowchart LR\n  A[开始] --> B{成功?}\n  B -->|是| C[结束]\n  B -->|否| A\n```\n\n"
            "```mermaid\nflowchart LR\n  A[ --> \n```\n\n"
            "![红色](<images/红 1.png>) ![没有](none.png) ![徽章](https://example.com/badge.svg)\n\n"
            "<script>window.hacked = 1</script><img src=x onerror=\"window.hacked = 2\"><b id=\"editor\" style=\"position:fixed\" onclick=\"window.hacked=3\">粗</b>\n");
        type("cd " + folder_ + " && clear && echo docs/a.md");
        QTRY_VERIFY(view_->plainText().startsWith("docs/a.md"));
        clickLink(3, 0);
        QTRY_VERIFY2(editor(), qPrintable("没有打开编辑器：" + state()));
        QTRY_VERIFY_WITH_TIMEOUT(reading(), 20000);
        QTRY_COMPARE(title(), "docs/a.md");
        QCOMPARE(words("h1"), "标题 One");
        QCOMPARE(words("pre"), "name: 示例");
        QCOMPARE(words("strong"), "重点");
        QCOMPARE(count("table td"), 2);
        QVERIFY(ask("getComputedStyle(document.querySelectorAll('#reader td')[1]).textAlign").toString().endsWith("right"));
        QCOMPARE(count("li[data-task=todo]"), 1);
        QCOMPARE(count("li[data-task=done]"), 1);
        QCOMPARE(words("li[data-task=done]"), "做完");
        QVERIFY(count("code .hljs-comment") > 0);
        QCOMPARE(count("p:first-of-type a"), 3);  // README.md 不是网址
        // 流程图画好了，写错的那个说明原因
        QTRY_COMPARE_WITH_TIMEOUT(count(".diagramPicture svg"), 1, 10000);
        QTRY_COMPARE(count(".diagramError"), 1);
        QVERIFY(words(".diagramPicture").contains("开始"));
        // 本机的图片显示，其余的说明
        QTRY_COMPARE(ask("document.querySelector('#reader img[alt=\"红色\"]').naturalWidth").toInt(), 80);
        QTRY_COMPARE(count("span.noImage"), 2);
        QCOMPARE(words("a.noImage"), "图片：徽章");
        QCOMPARE(ask("String(window.hacked)").toString(), "undefined");
        QCOMPARE(count(":is(script, [onerror], [onclick], [style*=fixed], #editor)"), 0);
        QTest::qWait(300);
        shot("preview");
        ask("document.getElementById('reader').scrollTop = 1e6; 1");
        QTest::qWait(300);
        shot("preview-end");
        QCOMPARE(content("docs/b.md"), "# 另一个\n");
    }

    // 在编辑和预览之间切换：没保存的修改也能预览，停在同一处；别处改过文件时预览跟着变
    void switchPreview() {
        QByteArray text;
        for (int i = 1; i <= 120; ++i) text += "第 " + QByteArray::number(i) + " 段\n\n";  // 第 n 段在第 2n-1 行
        put("a.md", text);
        put("b.cpp", "int x;\n");
        open("a.md", 101);
        QTRY_COMPARE_WITH_TIMEOUT(line(), 101, 10000);
        QVERIFY(!reading());
        QVERIFY(item("editorModes")->isVisible());
        const int top = ask("editor.getVisibleRanges()[0].startLineNumber").toInt();
        QVERIFY(top > 60 && top < 101);
        click("editorMode-1");
        QTRY_VERIFY(reading());
        QTRY_VERIFY2(qAbs(offset(top | 1)) < 60, qPrintable(QString::number(offset(top | 1))));
        // 键盘可以滚动，也可以保存
        const int before = ask("document.getElementById('reader').scrollTop").toInt();
        QTest::keyClick(win_, Qt::Key_PageDown);
        QTRY_VERIFY(ask("document.getElementById('reader').scrollTop").toInt() > before + 100);
        QTest::qWait(300);
        const int seen = ask("Math.ceil(preview.topLine())").toInt();
        shot("preview-key");
        QTest::keyClick(win_, Qt::Key_E);  // 与点击“编辑”相同，不写进文件
        QTRY_VERIFY(!reading());
        QTRY_VERIFY(qAbs(ask("editor.getVisibleRanges()[0].startLineNumber").toInt() - seen) <= 2);
        QCOMPARE(shown(), QString::fromUtf8(text));
        QTest::keyClick(win_, Qt::Key_E);  // 键盘已经在编辑器里，这一次是输入
        QTRY_COMPARE(shown().size(), QString::fromUtf8(text).size() + 1);
        QVERIFY(!reading());
        QTest::keyClick(win_, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(shown(), QString::fromUtf8(text));
        QVERIFY(line() >= seen - 2);  // 光标在看得见的地方
        // 没有保存的也能预览
        write("# New ");
        QTRY_VERIFY(title().startsWith("●"));
        click("editorMode-1");
        QTRY_COMPARE(words("h1"), "New 第 1 段");
        save();
        QTRY_COMPARE(content("a.md"), "# New " + text);
        QTRY_VERIFY(!title().startsWith("●"));

        // 在别处改过：停在原来的地方，没有变的部分不重画
        ask("preview.scrollTo(151); document.querySelector('#reader [data-line=\"151\"]').mark = 1; 1");
        QTRY_VERIFY(qAbs(offset(151)) < 3);
        QTest::qWait(400);
        put("a.md", "# Other\n\n多了一段\n\n" + text + "最后\n");
        QTRY_COMPARE_WITH_TIMEOUT(words("h1"), "Other", 5000);
        QVERIFY2(qAbs(offset(155)) < 3, qPrintable(QString::number(offset(155))));
        QCOMPARE(ask("document.querySelector('#reader [data-line=\"155\"]').mark").toInt(), 1);
        QCOMPARE(words("p:last-of-type"), "最后");

        // 其它文件没有预览。切换标签页以后还在原来的地方
        open("b.cpp");
        QTRY_COMPARE(shown(), "int x;\n");
        QVERIFY(!reading());
        QVERIFY(!item("editorModes")->isVisible());
        QTest::keyClick(win_, Qt::Key_PageDown, Qt::ControlModifier);
        QTRY_VERIFY(reading());
        QTRY_VERIFY(qAbs(offset(155)) < 3);
        QVERIFY(item("editorModes")->isVisible());
        QTest::keyClick(win_, Qt::Key_PageDown, Qt::ControlModifier);  // 预览时也可以用
        QTRY_VERIFY(!reading());
    }

    // 预览中的链接：别的文档、代码的某一行、网址和文档里的标题
    void previewLinks() {
        QByteArray more;
        for (int i = 0; i < 80; ++i) more += "一段\n\n";
        put("说明/a b.md", "[文档](../c.md) [代码](../src/x.cpp#L3) [网址](https://example.com/?q=1&r=2) [下面](#2-结尾-ok) [没有](no.md)\n\n" +
                               more + "## 2. 结尾 (OK)\n\n" + more);
        put("c.md", "# C\n");
        put("src/x.cpp", "1\n2\n3\n4\n");
        CerdrApi::of(engine_.get())->call("file.preview", {{"file", path("说明/a b.md")}});
        QTRY_COMPARE_WITH_TIMEOUT(words("a"), "文档", 10000);
        QTest::qWait(200);
        clickIn("a:nth-of-type(4)");
        QTRY_VERIFY(ask("document.getElementById('reader').scrollTop").toInt() > 1000);
        QTRY_COMPARE(offset(163), 8);
        ask("document.getElementById('reader').scrollTop = 0; 1");
        QTest::qWait(200);
        QDesktopServices::setUrlHandler("https", this, "openedUrl");
        clickIn("a:nth-of-type(3)");
        QTRY_COMPARE(opened_, QUrl("https://example.com/?q=1&r=2"));
        clickIn("a:nth-of-type(5)");
        QTRY_VERIFY(notice().contains("no.md"));
        click("noticeChoice-0");
        QTRY_COMPARE(notice(), "");
        QTest::qWait(200);
        clickIn("a:nth-of-type(2)");
        QTRY_COMPARE(line(), 3);
        QVERIFY(!reading());
        QCOMPARE(tabs().size(), 2);
        click("editorTab-a b.md");
        QTRY_VERIFY(reading());
        QTest::qWait(200);
        clickIn("a:nth-of-type(1)");
        QTRY_COMPARE(words("h1"), "C");
        QCOMPARE(tabs().size(), 3);
        // 请用户修改时是编辑
        open("c.md");
        QTRY_VERIFY(!reading());
        QCOMPARE(tabs().size(), 3);
    }

    // agent 请用户看文档，不等结果；已经在编辑时换成预览，没保存的修改还在。没有下载预览的库时仍然可以编辑
    void previewForAgent() {
        put("a.md", "# A\n");
        open("a.md");
        QTRY_COMPARE_WITH_TIMEOUT(shown(), "# A\n", 10000);
        write("x");
        resume();
        type("cd " + folder_ + " && clear && \"$CERDR_CLI\" call file.preview --file a.md && echo done-$?");
        QTRY_VERIFY2(view_->plainText().contains("done-0"), qPrintable(view_->plainText()));
        QTRY_VERIFY(reading());
        QCOMPARE(words("p"), "x# A");
        QCOMPARE(editor()->property("call").toString(), "");
        QVERIFY(editor()->property("dirty").toBool());
        click("editorMode-0");
        QTRY_VERIFY(!reading());
        ask("window.markdownit = undefined; 1");
        click("editorMode-1");
        QTRY_VERIFY2(notice().contains("setup.sh"), qPrintable(notice()));
        QVERIFY(!reading());
        write("y");
        QCOMPARE(shown(), "yx# A\n");
        save();
        QTRY_COMPARE(content("a.md"), "yx# A\n");
    }

    // 查看任何一个文档的样子和速度：CERDR_TEST_DOCUMENT=<文件> CERDR_SHOTS=<目录>，CERDR_TEST_LINE 转到某一行
    void otherDocument() {
        const QString file = qEnvironmentVariable("CERDR_TEST_DOCUMENT");
        if (file.isEmpty()) QSKIP("没有指定 CERDR_TEST_DOCUMENT");
        const QString theme = qEnvironmentVariable("CERDR_TEST_THEME", "dark");
        WindowTest::write("settings.json", "{ \"theme\": \"" + theme + "\" }");
        CerdrApi::of(engine_.get())->call("file.preview", {{"file", file}, {"line", qEnvironmentVariableIntValue("CERDR_TEST_LINE")}});
        QTRY_VERIFY_WITH_TIMEOUT(reading(), 10000);
        QTest::keyClick(win_, Qt::Key_M, kCtrlShift);
        QTest::qWait(1500);
        shot("document");
        qInfo().noquote() << ask("(() => { const text = reading.model.getValue(), show = t => preview.show(t, '/', 'file:///');"
            "const time = run => { const at = performance.now(); run(); document.body.offsetHeight; return Math.round(performance.now() - at) + ' 毫秒' };"
            "const again = time(() => show(text)), added = time(() => show('多一段\\n\\n' + text)); preview.body.replaceChildren();"
            "return text.length + ' 字，第一次 ' + time(() => show(text)) + '，没有变 ' + again + '，多一段 ' + added + '，找位置 ' + time(() => preview.topLine()) })()").toString();
        WindowTest::write("settings.json", "{}");
    }

    // 预览中按 Ctrl+F 查找，用键盘在各处之间移动，Esc 关闭
    void findInPreview() {
        QByteArray text = "# 标题\n\n有 **苹**果和 apple\n\n";
        for (int i = 0; i < 80; ++i) text += "一段\n\n";
        put("a.md", text + "第二个苹果，Apple\n");
        CerdrApi::of(engine_.get())->call("file.preview", {{"file", path("a.md")}});
        QTRY_VERIFY_WITH_TIMEOUT(reading(), 10000);
        QTest::qWait(200);
        click("editorPage");
        const auto scrolled = [&] { return ask("document.getElementById('reader').scrollTop").toInt(); };
        const auto count = [&] { return textOf("webFindCount"); };
        QTest::keyClick(win_, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(item("webFind") && item("webFind")->isVisible() && item("webFind")->hasActiveFocus());
        for (QChar c : QString("apple")) QTest::keyClick(win_, c.toLatin1());
        QTRY_COMPARE(count(), "1 / 2");
        QTRY_COMPARE(scrolled(), 0);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_COMPARE(count(), "2 / 2");
        QTRY_VERIFY(scrolled() > 1000);
        QTest::qWait(200);
        shot("find");
        QTest::keyClick(win_, Qt::Key_Return, Qt::ShiftModifier);
        QTRY_COMPARE(count(), "1 / 2");
        click("webFindBack");
        QTRY_COMPARE(count(), "2 / 2");
        item("webFind")->setProperty("text", "苹果");  // 一部分是粗体，也能找到
        QTRY_COMPARE(count(), "1 / 2");
        item("webFind")->setProperty("text", "香蕉");
        QTRY_COMPARE(count(), "没有");
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("webFind")->isVisible());
        // 键盘回到文档，切换到编辑时也关闭
        ask("document.getElementById('reader').scrollTop = 0; 1");
        QTest::keyClick(win_, Qt::Key_PageDown);
        QTRY_VERIFY(scrolled() > 100);
        QTest::keyClick(win_, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(item("webFind")->isVisible());
        QCOMPARE(item("webFind")->property("text").toString(), "香蕉");
        click("editorMode-0");
        QTRY_VERIFY(!reading() && !item("webFind")->isVisible());
        write("x");  // 键盘在编辑器里
    }

    // 在 .md 里粘贴图片：存在旁边的 images 目录，插入一行。别的文件里没有变化
    void pastesImages() {
        QImage red(80, 40, QImage::Format_RGB32);
        red.fill(QColor("#e53935"));
        put("docs/a.md", "one\ntwo\n");
        put("a.txt", "one\n");
        const auto paste = [&] { QTest::keyClick(win_, Qt::Key_V, Qt::ControlModifier); };
        const auto images = [&] { return QDir(path("docs/images")).entryList(QDir::Files); };
        open("docs/a.md");
        QTRY_COMPARE_WITH_TIMEOUT(shown(), "one\ntwo\n", 10000);
        write("x");
        copyImage(red);
        QTRY_COMPARE(ask("host.image").toString(), QString("true"));
        paste();
        static const QRegularExpression one("^x!\\[图片\\]\\(images/(\\d{8}-\\d{6}\\.png)\\)one\ntwo\n$");
        QTRY_VERIFY2(one.match(shown()).hasMatch(), qPrintable(shown()));
        QCOMPARE(images(), QStringList(one.match(shown()).captured(1)));
        QCOMPARE(QImage(path("docs/images/" + images()[0])).convertToFormat(red.format()), red);
        click("editorMode-1");
        QTRY_COMPARE_WITH_TIMEOUT(ask("document.querySelector('#reader img')?.naturalWidth").toInt(), 80, 10000);
        shot("paste-image");
        click("editorMode-0");
        QTRY_VERIFY(!reading());
        click("editorPage");
        QTest::keyClick(win_, Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(shown(), QString("xone\ntwo\n"));  // 一次撤销一整行，图片留下
        QCOMPARE(images().size(), 1);
        // 文件管理器里复制的
        QVERIFY(red.save(path("原图.png")));
        copyFiles({path("原图.png")});
        QTRY_COMPARE(ask("host.image").toString(), QString("true"));
        paste();
        QTRY_VERIFY2(shown().contains("![图片](images/"), qPrintable(shown()));
        QVERIFY(!shown().contains("原图"));
        QCOMPARE(images().size(), 2);
        // 太大的不能保存，说明原因
        const QString before = shown();
        auto* big = new QMimeData;
        big->setImageData(red);
        big->setData("image/png", QByteArray(25 << 20, 'x'));
        QGuiApplication::clipboard()->setMimeData(big);
        QTest::qWait(300);
        paste();
        QTRY_VERIFY2(notice().contains("太大"), qPrintable(notice()));
        QCOMPARE(shown(), before);
        shot("paste-image-failed");
        // 文字照常粘贴
        QGuiApplication::clipboard()->setText("words");
        QTRY_COMPARE(ask("host.image").toString(), QString("false"));
        click("editorPage");
        paste();
        QTRY_VERIFY2(shown().contains("words"), qPrintable(shown()));
        // 别的文件里不处理图片
        copyImage(red);
        open("a.txt");
        QTRY_COMPARE_WITH_TIMEOUT(shown(), "one\n", 10000);
        write("y");
        QCOMPARE(ask("host.image").toString(), QString("false"));
        paste();
        QTest::qWait(500);
        QCOMPARE(shown(), QString("yone\n"));
        QVERIFY(!QFileInfo::exists(path("images")));
        QCOMPARE(images().size(), 2);
        save();
        QTRY_COMPARE(content("a.txt"), "yone\n");
    }

    // 标题栏上复制文件的完整路径，在文件管理器中显示它
    void fileButtons() {
        put("目录/a b.md", "# A\n");
        QVERIFY(!inBar("editor", "copyFile"));
        open("目录/a b.md");
        QTRY_COMPARE_WITH_TIMEOUT(shown(), "# A\n", 10000);
        QTRY_VERIFY(inBar("editor", "copyFile") && inBar("editor", "copyFile")->isVisible());
        QQuickItem* const name = inBar("editor", "barTitle");
        const auto press = [&](const char* button) {
            QQuickItem* const b = inBar("editor", button);
            QTest::mouseClick(win_, Qt::LeftButton, Qt::NoModifier, b->mapToScene({b->width() / 2, b->height() / 2}).toPoint());
        };
        QVERIFY(inBar("editor", "copyFile")->mapToScene({0, 0}).x() >= name->mapToScene({name->width(), 0}).x());
        QGuiApplication::clipboard()->setText("别的");
        press("copyFile");
        QTRY_COMPARE(QGuiApplication::clipboard()->text(), path("目录/a b.md"));
        QTest::qWait(100);
        shot("file-buttons");
        QDesktopServices::setUrlHandler("file", this, "openedUrl");
        press("showFile");
        QTRY_COMPARE(opened_, QUrl::fromLocalFile(path("目录")));
        QDesktopServices::unsetUrlHandler("file");
        // 终端里没有文件
        if (QQuickItem* const other = inBar("terminal", "copyFile")) QVERIFY(!other->isVisible());
    }

    // 预览中的文档，网页重新载入或者窗口重新打开以后，仍然是预览，在原来的地方；换主题时颜色跟着变
    void previewComesBack() {
        QByteArray text = "```mermaid\nflowchart LR\n  A --> B\n```\n\n";
        for (int i = 1; i <= 120; ++i) text += "第 " + QByteArray::number(i) + " 段\n\n";
        put("a.md", text);
        CerdrApi::of(engine_.get())->call("file.preview", {{"file", path("a.md")}, {"line", 102}});
        QTRY_VERIFY_WITH_TIMEOUT(reading(), 10000);
        QTRY_VERIFY(offset(102) > 20 && offset(102) < 300);  // 上面留出几行
        QTRY_COMPARE_WITH_TIMEOUT(count(".diagramPicture svg"), 1, 10000);
        QTRY_VERIFY(offset(102) > 20 && offset(102) < 300);  // 流程图画好以后仍在原来的地方
        const int at = offset(102);
        QTest::qWait(500);
        ::kill(item("editorPage")->property("view").value<QQuickItem*>()->property("renderProcessPid").toInt(), SIGKILL);
        QTest::qWait(500);
        QTRY_VERIFY_WITH_TIMEOUT(reading(), 10000);
        QTRY_VERIFY2(qAbs(offset(102) - at) < 4, qPrintable(QString("%1 %2").arg(at).arg(offset(102))));
        QTRY_COMPARE_WITH_TIMEOUT(count(".diagramPicture svg"), 1, 10000);
        QTRY_VERIFY(qAbs(offset(102) - at) < 4);

        // 换主题：文字、流程图和下面的编辑器
        const auto color = [&](const QString& of) { return ask("getComputedStyle(" + of + ").color").toString(); };
        const QString text1 = color("preview.body"), drawn = ask("document.querySelector('.diagramPicture').innerHTML").toString();
        WindowTest::write("settings.json", R"({ "theme": "light" })");
        QTRY_VERIFY(color("preview.body") != text1);
        QTRY_VERIFY(count(".diagramPicture svg") == 1 && ask("document.querySelector('.diagramPicture').innerHTML").toString() != drawn);
        QTest::qWait(300);
        shot("preview-light");
        click("editorMode-0");
        QTRY_VERIFY(!reading());
        QTest::qWait(300);
        shot("editor-light");
        QCOMPARE(ask("getComputedStyle(document.querySelector('.monaco-editor')).backgroundColor").toString(),
                 [](QColor c) { return QString("rgb(%1, %2, %3)").arg(c.red()).arg(c.green()).arg(c.blue()); }(CerdrApi::of(engine_.get())->theme()->background()));
        WindowTest::write("settings.json", "{}");
        click("editorMode-1");
        QTRY_VERIFY(reading());
        QTRY_VERIFY2(qAbs(offset(102) - at) < 30, qPrintable(QString("%1 %2").arg(at).arg(offset(102))));
        const int now = offset(102);
        QTest::qWait(700);

        engine_.reset();
        openWindow();
        QTRY_VERIFY(editor());
        QTRY_VERIFY_WITH_TIMEOUT(reading(), 10000);
        QTRY_VERIFY2(qAbs(offset(102) - now) < 4, qPrintable(QString("%1 %2").arg(now).arg(offset(102))));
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
        click("noticeChoice-0");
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
        QTRY_VERIFY(textOf("editorHint").startsWith("按 Ctrl+") && textOf("editorHint").contains("按住 Ctrl"));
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
        QTRY_VERIFY(item("noticeChoice-2"));
        shot("editor-changed");
        QCOMPARE(content("a.txt"), "一\n二\n三\n别人的\n");
        // 使用新的内容，撤销后回到自己的
        click("noticeChoice-1");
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
        QTRY_VERIFY(notice().contains("在别处改过") && item("noticeChoice-2"));
        click("noticeChoice-2");
        QTRY_COMPARE(content("a.txt"), "2mine一\n二\n三\n");
        QTRY_COMPARE(notice(), QString());

        // 删除以后保存
        write("3");
        QTRY_VERIFY(title().startsWith("●"));
        QVERIFY(QFile::remove(path("a.txt")));
        save();
        QTRY_VERIFY2(notice().contains("已经不在了"), qPrintable(notice()));
        QVERIFY(!QFile::exists(path("a.txt")));
        click("noticeChoice-0");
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
    // 换主题时已经打开的编辑器跟着变化，内容和位置不变
    void followsTheme() {
        put("a.txt", "one\ntwo\n");
        open("a.txt");
        QTRY_COMPARE_WITH_TIMEOUT(shown(), "one\ntwo\n", 10000);
        const QString back = "getComputedStyle(document.querySelector('.monaco-editor .monaco-editor-background')).backgroundColor";
        QTRY_COMPARE(ask(back).toString(), "rgb(30, 30, 30)");
        const QString text = "getComputedStyle(document.querySelector('.view-line span span')).color";
        QTRY_COMPARE(ask(text).toString(), "rgb(212, 212, 212)");
        WindowTest::write("settings.json", "{ \"theme\": { \"base\": \"light\", \"background\": \"#fdf6e3\", \"text\": \"#433422\", \"terminalFontSize\": 15 } }");
        QTRY_COMPARE(ask(back).toString(), "rgb(253, 246, 227)");
        QTRY_COMPARE(ask(text).toString(), "rgb(67, 52, 34)");
        QTRY_COMPARE(ask("editor.getOption(monaco.editor.EditorOption.fontSize)").toDouble(), ask("parseFloat(getComputedStyle(document.documentElement).getPropertyValue('--terminalFontSize'))").toDouble());
        QCOMPARE(shown(), "one\ntwo\n");
        WindowTest::write("settings.json", "{}");
        QTRY_COMPARE(ask(back).toString(), "rgb(30, 30, 30)");
    }

    void comparesWithTheFile() {
        const QString theirs = "comparison ? comparison.original.getValue() : ''", mine = "comparison ? comparison.editor.getModifiedEditor().getValue() : ''";
        const auto start = [&](const QByteArray& other) {
            put("a.txt", other);
            QTRY_VERIFY2(notice().contains("在别处改过") && item("noticeChoice-2"), qPrintable(notice()));
            click("noticeChoice-0");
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
        item("editorPage")->forceActiveFocus();  // 不用点击：它可能在下一行之后才生效，把光标带走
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
        click("noticeChoice-2");
        QTRY_COMPARE(ask("comparison === null").toBool(), true);
        QVERIFY(notice().contains("在别处改过"));
        QCOMPARE(content("a.txt"), "别人的\n");
        QVERIFY(title().startsWith("●"));
        click("noticeChoice-0");
        QTRY_COMPARE(ask(theirs).toString(), "别人的\n");
        put("b.txt", "b\n");
        open("b.txt");
        QTRY_COMPARE(shown(), "b\n");
        QCOMPARE(ask("comparison === null").toBool(), true);
        open("a.txt");
        QTRY_VERIFY(shown().contains("mine"));

        // 使用别处的
        start("别人的 2\n");
        click("noticeChoice-1");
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
        QPointer<QQuickItem> hidden = item("editorPage");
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

    // 按名称查找并打开，编辑器里也可以按 Ctrl+P
    void findsFiles() {
        const auto git = [&](const QStringList& args) {
            QProcess p;
            p.setWorkingDirectory(folder_);
            p.start("git", QStringList{"-c", "user.name=t", "-c", "user.email=t@example.com"} + args);
            QVERIFY(p.waitForFinished(5000) && p.exitCode() == 0);
        };
        const auto found = [&] {
            QStringList names;
            if (QQuickItem* list = item("foundFiles")) {
                for (QQuickItem* i : allItems(list))
                    if (i->objectName().startsWith("found-")) names.append(i->property("index").toString() + " " + i->objectName().mid(6));
                std::ranges::sort(names);
            }
            return names;
        };
        const auto keys = [&](const char* text) {
            for (const char* c = text; *c; ++c) QTest::keyClick(win_, *c);
        };
        const auto finder = [&] { return item("fileFilter") && item("fileFilter")->hasActiveFocus(); };
        QByteArray lines;
        for (int i = 1; i <= 100; ++i) lines += "line " + QByteArray::number(i) + "\n";
        for (const char* name : {"src/server/main.cpp", "src/window/main.cpp", "src/window/PanelArea.qml", "docs/说明 一.md", "gone.txt"}) put(name, lines);
        put(".gitignore", "out/\n");
        git({"init", "-q"});
        git({"add", "."});
        git({"commit", "-qm", "1"});
        put("out/main.cpp", "不列出\n");
        put("src/new.h", "new\n");
        put("src/window/main.cpp", lines + "end\n");
        QVERIFY(QFile::remove(path("gone.txt")));

        // 在子目录中也查找整个项目。先列出有改动的
        const QString shell = current();
        type("cd '" + path("docs") + "'");
        QTRY_COMPARE(info(shell)->cwd(), path("docs"));
        QTest::keyClick(win_, Qt::Key_O, kCtrlShift);
        QTRY_VERIFY(finder());
        QTRY_COMPARE(found(), QStringList({"0 src/window/main.cpp", "1 src/new.h", "2 .gitignore", "3 docs/说明 一.md",
                                           "4 src/server/main.cpp", "5 src/window/PanelArea.qml"}));
        QTRY_VERIFY2(textOf("findingIn").endsWith(" · 6 个文件"), qPrintable(textOf("findingIn")));
        shot("finder");
        // 有改动的在前，几个词都要符合，也可以只写几个字母
        keys("main");
        QTRY_COMPARE(found(), QStringList({"0 src/window/main.cpp", "1 src/server/main.cpp"}));
        shot("finder-main");
        keys(" ser");
        QTRY_COMPARE(found(), QStringList({"0 src/server/main.cpp"}));
        item("fileFilter")->setProperty("text", "pare");
        QTRY_COMPARE(found(), QStringList({"0 src/window/PanelArea.qml"}));
        item("fileFilter")->setProperty("text", "");
        keys("zzz");
        QTRY_COMPARE(found(), QStringList());
        QTest::keyClick(win_, Qt::Key_Return);  // 没有找到时不做什么
        QTest::qWait(100);
        QVERIFY(finder());
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("fileFinder") && findView() && view_->hasActiveFocus());
        QVERIFY(!editor());

        // 上下键选择，回车打开到指定的行
        QTest::keyClick(win_, Qt::Key_O, kCtrlShift);
        QTRY_VERIFY(finder());
        QTRY_COMPARE(found().size(), 6);
        keys("main.cpp:42");
        QTRY_COMPARE(found().size(), 2);
        QTest::keyClick(win_, Qt::Key_Down);
        QTest::keyClick(win_, Qt::Key_Down);  // 已经是最后一个
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(!item("fileFinder") && editor());
        QTRY_COMPARE_WITH_TIMEOUT(shown(), QString(lines), 10000);
        QTRY_COMPARE(line(), 42);
        QCOMPARE(title(), path("src/server/main.cpp"));

        // 完整的路径：项目以外的文件，先选中目录，再输入文件名和行号
        const QString other = dir_.path() + "/其它 目录/$(x)";
        QVERIFY(QDir().mkpath(other));
        for (const char* name : {"a.txt", "a.txt.old", ".hidden"}) {
            QFile f(other + '/' + name);
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write(lines) > 0);
        }
        QTest::keyClick(win_, Qt::Key_O, kCtrlShift);
        QTRY_VERIFY(finder());
        QTRY_COMPARE(found().size(), 6);
        item("fileFilter")->setProperty("text", dir_.path() + "/其它");
        QTRY_COMPARE(found(), QStringList({"0 " + dir_.path() + "/其它 目录/"}));
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_COMPARE(found(), QStringList({"0 " + other + "/"}));
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_COMPARE(found(), QStringList({"0 " + other + "/a.txt", "1 " + other + "/a.txt.old"}));
        shot("finder-path");
        keys("a.txt:7");
        QTRY_COMPARE(found().size(), 2);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(!item("fileFinder"));
        QTRY_COMPARE(title(), other + "/a.txt");
        QTRY_COMPARE(line(), 7);
        // 没有这样的路径时，仍按名称的一部分查找
        QTest::keyClick(win_, Qt::Key_O, kCtrlShift);
        QTRY_VERIFY(finder());
        item("fileFilter")->setProperty("text", "/server/");
        QTRY_COMPARE(found(), QStringList({"0 src/server/main.cpp"}));
        QTest::qWait(300);
        QCOMPARE(found().size(), 1);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_COMPARE(title(), path("src/server/main.cpp"));
        QTRY_COMPARE(tabs().size(), 2);
        QTRY_COMPARE(shown(), QString(lines));

        // 在编辑器中按 Ctrl+P，查找的是工作区所在的项目；用鼠标选择。取消后回到编辑器
        click("editorPage");
        QTRY_VERIFY(ask("document.hasFocus()").toBool());
        QTest::keyClick(win_, Qt::Key_P, Qt::ControlModifier);
        QTRY_VERIFY(finder());
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("fileFinder"));
        QTRY_VERIFY(ask("document.hasFocus()").toBool());
        CerdrApi::of(engine_.get())->call("file.open", {{"folder", path("src")}});
        QTRY_VERIFY(finder() && item("found-docs/说明 一.md"));
        click("found-docs/说明 一.md");
        QTRY_COMPARE(title(), "说明 一.md");  // 工作区在 docs 目录
        QTRY_COMPARE(tabs().size(), 3);

        // 不在 git 仓库中的目录，不列出隐藏的；目录不存在时说明原因
        const QString plain = QFileInfo(dir_.path()).canonicalFilePath() + "/plain";
        QVERIFY(QDir().mkpath(plain + "/a/.hidden") && QDir().mkpath(plain + "/node_modules"));
        for (const char* name : {"/a/one.txt", "/two.txt", "/a/.hidden/x.txt", "/.y.txt", "/node_modules/z.txt"}) {
            QFile f(plain + name);
            QVERIFY(f.open(QIODevice::WriteOnly));
        }
        CerdrApi::of(engine_.get())->call("file.open", {{"folder", plain}});
        QTRY_VERIFY(finder());
        QTRY_COMPARE(found().size(), 2);
        QVERIFY(item("found-a/one.txt") && item("found-two.txt"));
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("fileFinder"));
        CerdrApi::of(engine_.get())->call("file.open", {{"folder", plain + "/none"}});
        QTRY_VERIFY(finder());
        QTRY_VERIFY(!item("fileFinder")->property("problem").toString().isEmpty());
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("fileFinder"));
        findView();
        view_->forceActiveFocus();
        type("cd /");
        QCOMPARE(problem(), QString());
    }

    // 从审阅里打开文件，改过以后审阅里说明又有改动
    void opensFromReview() {
        const auto git = [&](const QStringList& args) {
            QProcess p;
            p.setWorkingDirectory(folder_);
            p.start("git", QStringList{"-c", "user.name=t", "-c", "user.email=t@example.com"} + args);
            QVERIFY(p.waitForFinished(5000) && p.exitCode() == 0);
        };
        QByteArray lines;
        for (int i = 1; i <= 60; ++i) lines += "line " + QByteArray::number(i) + "\n";
        put("src/a.txt", lines);
        put("gone.txt", "gone\n");
        git({"init", "-q"});
        git({"add", "."});
        git({"commit", "-qm", "1"});
        QByteArray now = lines;
        now.replace("line 40\n", "changed 40\nnew 41\n").replace("line 45\n", "");
        put("src/a.txt", now);
        QVERIFY(QFile::remove(path("gone.txt")));
        openPanel({{"function", "diff.view"}, {"input", QJsonObject{{"repo", path("src")}}}});
        QTRY_VERIFY(item("review"));
        QTRY_VERIFY2(textOf("about").startsWith("2 个文件"), qPrintable(textOf("about")));
        QTest::qWait(100);

        // 其中一行在画面上的元素
        const auto part = [&](const QString& name, const QString& text) -> QQuickItem* {
            for (QQuickItem* i : allItems(item("changes"))) {
                if (i->objectName() != name || !i->isVisible()) continue;
                for (QQuickItem* row = i; row; row = row->parentItem()) {
                    const QVariantMap about = row->property("modelData").toMap();
                    if (about.isEmpty()) continue;
                    if (about["text"].toString() == text || (name == "openFile" && about["file"].toString() == text)) return i;
                    break;
                }
            }
            return nullptr;
        };
        const auto seen = [&](QQuickItem* i) {  // 整个在看得见的范围里
            QQuickItem* list = item("changes");
            const double y = i ? i->mapToItem(list, {0, 0}).y() : -1;
            return y >= 0 && y + i->height() <= list->height();
        };
        const auto press = [&](QQuickItem* i) {
            QVERIFY(i);
            for (QQuickItem* row = i; row; row = row->parentItem())
                if (row->property("review").isValid() && !seen(i))
                    QMetaObject::invokeMethod(item("changes"), "positionViewAtIndex", row->property("index").toInt(), 1);
            QTest::qWait(50);
            QVERIFY(seen(i));
            QTest::mouseClick(win_, Qt::LeftButton, {}, i->mapToScene({i->width() / 2, i->height() / 2}).toPoint());
        };
        // 点击行号，打开到这一行，不会同时写意见。改动前的行转到改动后的位置
        QVERIFY(!part("openFile", "gone.txt"));  // 已经删除的不能打开
        QVERIFY(part("openFile", "src/a.txt"));
        QTest::mouseMove(win_, part("lineNumbers", "new 41")->mapToScene({20, 5}).toPoint());
        QTRY_COMPARE(win_->cursor().shape(), Qt::PointingHandCursor);
        QTest::qWait(100);
        shot("review-open");
        press(part("lineNumbers", "new 41"));
        QTRY_VERIFY(editor());
        QCOMPARE(item("review")->property("editing").toString(), QString());
        QTRY_COMPARE_WITH_TIMEOUT(shown(), QString(now), 10000);
        QTRY_COMPARE(line(), 41);
        QCOMPARE(title(), path("src/a.txt"));
        QTest::qWait(200);
        QTRY_VERIFY(seen(part("lineNumbers", "new 41")));  // 编辑器占去一半，刚才那一行仍然看得见
        shot("review-and-editor");
        QTRY_VERIFY(part("lineNumbers", "line 45"));
        press(part("lineNumbers", "line 45"));
        QTRY_COMPARE(line(), 46);
        press(part("openFile", "src/a.txt"));  // 第一处改动
        QTRY_COMPARE(line(), 40);

        // 保存以后，审阅里说明又有改动，刷新后消失
        QTest::qWait(1200);
        QCOMPARE(textOf("refresh"), "刷新");
        write("mine");
        save();
        QTRY_COMPARE(content("src/a.txt"), "mine" + now);
        QTRY_COMPARE(textOf("refresh"), "又有改动，刷新");
        click("refresh");
        QTRY_COMPARE(textOf("refresh"), "刷新");
        QTRY_VERIFY(part("lineNumbers", "mineline 1"));
        QTest::qWait(1300);
        QCOMPARE(textOf("refresh"), "刷新");
        put("src/a.txt", lines);  // 改回原来的内容，刷新后不再列出
        QTRY_COMPARE(textOf("refresh"), "又有改动，刷新");
        click("refresh");
        QTRY_VERIFY2(textOf("about").startsWith("1 个文件"), qPrintable(textOf("about")));
        QVERIFY(!part("openFile", "src/a.txt"));
        QMetaObject::invokeMethod(item("review"), "close");
        QTRY_VERIFY(!item("review"));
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
        QTRY_VERIFY(item("noticeChoice-2"));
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
        QTRY_VERIFY(!item("editorPage")->property("ready").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(item("editorPage")->property("ready").toBool(), 10000);
        QTRY_COMPARE(shown(), "mine一\n二\n三\n");
        // 恢复以后可以保存
        QTRY_VERIFY(notice().contains("在别处改过") && item("noticeChoice-2"));
        click("noticeChoice-2");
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
