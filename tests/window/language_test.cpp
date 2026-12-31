// 编辑器里的语法检查：波浪线、原因、说明和错误的数量，语言服务器什么时候启动和结束，不能检查时怎样说明；
// 跳转：转到定义和返回，列出引用；补全和参数提示。
// 用一个假的语言服务器，最后用真正的 clangd 和 qmlls 各检查一遍，没有安装时跳过。
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStandardPaths>
#include <csignal>

#include "window_test.h"

class LanguageTest : public WindowTest {
    Q_OBJECT
    QString folder_;  // 这一项的项目
    QStringList before_;  // 这一项开始之前的 log

    QQuickItem* editor() const { return item("editor"); }
    QString path(const QString& name) const { return folder_ + "/" + name; }
    void put(const QString& name, const QByteArray& content) const {
        QDir().mkpath(QFileInfo(path(name)).path());
        QFile f(path(name));
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write(content) == content.size());
    }
    void open(const QString& name) { CerdrApi::of(engine_.get())->call("text.edit", {{"file", path(name)}}); }
    QVariant ask(const QString& code) { return editor() ? askPage("editorPage", code) : "没有编辑器"; }
    QString shown() { return ask("editor && editor.getModel() ? editor.getValue() : ''").toString(); }
    int line() { return ask("editor.getPosition().lineNumber").toInt(); }
    QString check() const { return editor() && item("editorCheck") && item("editorCheck")->isVisible() ? textOf("editorCheck") : QString(); }
    QString notice() const { return item("noticeText") && item("noticeText")->isVisible() ? textOf("noticeText") : QString(); }
    // 画出来的波浪线，例如“1:5-8 第 1 行的 bad 不对”
    QStringList marks() {
        return ask("monaco.editor.getModelMarkers({ resource: editor.getModel().uri }).map(m => "
                   "`${m.startLineNumber}:${m.startColumn}-${m.endColumn} ${m.message}`)").toStringList();
    }
    void insert(int line, int column, const QString& text) {
        ask(QStringLiteral("editor.executeEdits('test', [{ range: new monaco.Range(%1, %2, %1, %2), text: %3 }]); 1").arg(line).arg(column)
                .arg(QString::fromUtf8(QJsonDocument(QJsonArray{text}).toJson(QJsonDocument::Compact)).mid(1).chopped(1)));
    }

    // 一个字在窗口的什么地方
    QPoint placeOf(int line, int column) {
        const QVariantList at = ask(QStringLiteral("(() => { const p = editor.getScrolledVisiblePosition({ lineNumber: %1, column: %2 }), r = editor.getDomNode().getBoundingClientRect();"
                                                   "return [r.x + p.left + 3, r.y + p.top + p.height / 2] })()").arg(line).arg(column)).toList();
        return item("editorPage")->mapToScene({at.value(0).toDouble(), at.value(1).toDouble()}).toPoint();
    }
    // 网页中一个元素的中间
    QPoint inPage(const QString& element) {
        const QVariantList at = ask("(r => [r.x + r.width / 2, r.y + r.height / 2])(" + element + ".getBoundingClientRect())").toList();
        return item("editorPage")->mapToScene({at.value(0).toDouble(), at.value(1).toDouble()}).toPoint();
    }
    // 把鼠标停在一个字上
    void hover(int line, int column) {
        const QPoint to = placeOf(line, column);
        QTest::mouseMove(win_, to - QPoint(1, 0));
        QTest::qWait(30);
        QTest::mouseMove(win_, to);
    }
    QString words() { return ask("[...document.querySelectorAll('.monaco-hover')].map(h => h.textContent).join('|')").toString(); }

    // ---- 跳转 ----
    // 正在哪里，例如“src/a.fake 3:5”
    QString place() { return editor()->property("title").toString().remove("● ").remove(folder_ + "/") + " " + ask("(p => p.lineNumber + ':' + p.column)(editor.getPosition())").toString(); }
    void moveTo(int line, int column) { ask(QStringLiteral("editor.focus(); editor.setPosition({ lineNumber: %1, column: %2 }); 1").arg(line).arg(column)); }
    void key(int key, Qt::KeyboardModifiers mods = {}) { QTest::keyClick(win_, Qt::Key(key), mods); }
    QList<QObject*> files() const {
        QList<QObject*> all;
        for (const QVariant& f : editor()->property("files").value<QJSValue>().toVariant().toList()) all.append(f.value<QObject*>());
        return all;
    }
    QStringList tabs() const {
        QStringList names;
        for (const QObject* f : files()) names.append(f->property("name").toString() + (f->property("passing").toBool() ? "*" : ""));
        return names;
    }
    void putOutside(const QString& name, const QByteArray& content) const {
        const QString at = dir_.path() + "/fake/outside/" + name;
        QDir().mkpath(QFileInfo(at).path());
        QFile f(at);
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write(content) == content.size());
    }

    // ---- 补全 ----
    void typeKeys(const char* text) { for (; *text; ++text) *text == '\n' ? key(Qt::Key_Return) : QTest::keyClick(win_, *text); }
    void setText(const QString& text) { ask("editor.setValue(" + QString::fromUtf8(QJsonDocument(QJsonArray{text}).toJson(QJsonDocument::Compact)) + "[0]); 1"); }
    QStringList candidates() { return ask("[...document.querySelectorAll('.suggest-widget.visible .monaco-list-row')].map(r => r.textContent)").toStringList(); }
    // 参数的提示，正在写的参数用【】括起来
    QString hint() {
        return ask("(w => w ? [...w.querySelectorAll('.signature .code span')].map(s => s.classList.contains('active') ? '【' + s.textContent + '】' : s.textContent).join('') : '')"
                   "(document.querySelector('.parameter-hints-widget.visible'))").toString();
    }

    // ---- 假的语言服务器 ----
    QString readBeside(const QString& name) const {
        QFile f(dir_.path() + "/fake/" + name);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }
    QStringList log() const { return readBeside("log").split('\n', Qt::SkipEmptyParts).mid(before_.size()); }
    int count(const QString& line) const { return log().filter(QRegularExpression("^" + line)).size(); }
    int pid() const {
        const QStringList all = log().filter(QRegularExpression("^start "));
        return all.isEmpty() ? 0 : all.last().section(' ', 1, 1).toInt();
    }
    static bool alive(int pid) {
        QFile f(QStringLiteral("/proc/%1/stat").arg(pid));
        return pid > 0 && f.open(QIODevice::ReadOnly) && QString::fromUtf8(f.readAll()).section(')', 1).section(' ', 1, 1) != "Z";
    }
    // 不能检查时的说明
    QString help() const {
        QObject* file = editor() ? editor()->property("current").value<QObject*>() : nullptr;
        return file ? file->property("check").toMap()["help"].toString() : QString();
    }
    // fields 是 languages 中另外的字段
    void install(const QString& id, const QString& extension, const QString& fields = {}, const QString& program = {}) const {
        write("mods/" + id + "/mod.json", QStringLiteral(R"({"id": "%1", "title": "%1", "languages": [{"id": "%1", "extensions": ["%2"], "server": ["%3"]%4}]})")
            .arg(id, extension, program.isEmpty() ? dir_.path() + "/fake/fake-ls" : program, fields.isEmpty() ? "" : ", " + fields));
        QTRY_VERIFY(!CerdrApi::of(engine_.get())->catalog()->language("x" + extension).isEmpty());
    }

private slots:
    void init() {
        folder_ = QFileInfo(dir_.path()).canonicalFilePath() + "/项目 " + QTest::currentTestFunction();
        QVERIFY(QDir().mkpath(folder_ + "/.git"));
        put(".git/HEAD", "ref: refs/heads/main\n");
        if (!engine_) openWindow();
        if (!QFile::exists(dir_.path() + "/fake")) {
            QVERIFY(QDir().mkpath(dir_.path() + "/fake"));
            const QString program = dir_.path() + "/fake/fake-ls";
            QVERIFY(QFile::copy(QFileInfo(__FILE__).path() + "/fake_language_server.py", program));
            QVERIFY(QFile::setPermissions(program, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
            install("fake", ".fake");
        }
        before_ = readBeside("log").split('\n', Qt::SkipEmptyParts);
        QTRY_VERIFY(findView());
    }
    void cleanup() {
        if (!editor()) return;
        const int running = pid();
        QMetaObject::invokeMethod(editor(), "close");
        QTRY_VERIFY(!editor());
        QTRY_VERIFY_WITH_TIMEOUT(!alive(running), 15000);  // 关闭编辑器以后没有留下。很忙时超过过 5 秒
    }

    // 波浪线、数量、原因和说明
    void showsProblems() {
        put("src/a 1.fake", "one bad\nfine\n汉字😀 bad odd\n");
        open("src/a 1.fake");
        QTRY_COMPARE_WITH_TIMEOUT(check(), "2 个错误，1 个警告", 20000);
        QCOMPARE(marks(), QStringList({"1:5-8 第 1 行的 bad 不对", "3:6-9 第 3 行的 bad 不对", "3:10-13 第 3 行的 odd 不对"}));
        QCOMPARE(log().value(0).section(' ', 2), folder_);
        QCOMPARE(count("root file://" + QRegularExpression::escape(folder_) + "$"), 1);
        QCOMPARE(count("language fake"), 1);
        QTRY_COMPARE(ask("document.querySelectorAll('.squiggly-error').length").toInt(), 2);
        QCOMPARE(ask("document.querySelectorAll('.squiggly-warning').length").toInt(), 1);
        QTRY_COMPARE(item("editorCheck")->property("color").value<QColor>(), CerdrApi::of(engine_.get())->theme()->property("error").value<QColor>());
        shot("language-problems");

        // 点击数量依次转到各处，F8 也一样
        ask("editor.setPosition({ lineNumber: 2, column: 1 }); 1");
        click("editorCheck");
        QTRY_COMPARE(line(), 3);
        QTRY_VERIFY(ask("document.querySelector('.marker-widget')?.textContent ?? ''").toString().contains("第 3 行的 bad"));
        shot("language-next");
        QTRY_VERIFY(focused().contains("editor") || editor()->hasActiveFocus());
        QTest::keyClick(win_, Qt::Key_F8);
        QTRY_VERIFY(ask("document.querySelector('.marker-widget')?.textContent ?? ''").toString().contains("odd"));
        QTest::keyClick(win_, Qt::Key_F8);
        QTRY_COMPARE(line(), 1);
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_COMPARE(ask("document.querySelector('.marker-widget')?.textContent ?? ''").toString(), "");

        // 鼠标停下时，显示原因和说明
        hover(1, 6);
        QTRY_VERIFY2(words().contains("第 1 行的 bad 不对") && words().contains("说明：bad"), qPrintable(words()));
        shot("language-hover");
        hover(2, 2);
        QTRY_VERIFY2(words().contains("说明：fine") && !words().contains("不对"), qPrintable(words()));

        // 改好以后消失。没有保存也检查
        ask("editor.executeEdits('test', [{ range: editor.getModel().getFullModelRange(), text: 'fine' }]); 1");
        QTRY_COMPARE(check(), "没有错误");
        QCOMPARE(marks(), QStringList());
        ask("editor.trigger('test', 'undo'); 1");
        QTRY_COMPARE(check(), "2 个错误，1 个警告");
        QCOMPARE(problem(), QString());
    }

    // 传过去的修改与编辑器里的相同，不管怎样改；检查只用最新的内容
    void sendsEdits() {
        put("a.fake", "一二😀三\r\nsecond\r\nthird bad\r\n");
        open("a.fake");
        QTRY_COMPARE_WITH_TIMEOUT(check(), "1 个错误", 20000);
        const auto same = [&] { return readBeside("text") == shown(); };
        QVERIFY(same());
        insert(1, 5, "x\r\ny😀");
        insert(4, 1, "又");
        QTRY_VERIFY(same());
        // 一次改几处：列选择以后输入
        ask("editor.setSelections([1, 2, 3].map(n => new monaco.Selection(n, 1, n, 2))); editor.trigger('keyboard', 'type', { text: '几处' }); 1");
        QTRY_VERIFY(same());
        ask("editor.trigger('test', 'undo'); editor.trigger('test', 'undo'); editor.trigger('test', 'redo'); 1");
        QTRY_VERIFY(same());
        ask("editor.getModel().setEOL(0); 1");
        QTRY_VERIFY(same());
        QTRY_COMPARE(check(), "1 个错误");
        // 在别处改过，编辑器换成新的内容
        ask("editor.getModel().setValue('x'); 1");
        QTRY_VERIFY(same());
        QMetaObject::invokeMethod(editor(), "useTheirs", Q_ARG(QVariant, editor()->property("current")));
        QTRY_VERIFY(shown().startsWith("一二"));
        put("a.fake", "bad\nbad\nbad\n");
        QTRY_VERIFY2_WITH_TIMEOUT(check() == "3 个错误", qPrintable(check() + help()), 5000);
        QVERIFY(same());
        QCOMPARE(problem(), QString());
    }

    // 几个文件用同一个，切换到的才打开；都关闭以后结束。保存和回到编辑器时请它重新检查
    void sharesOne() {
        put("a.fake", "bad\n");
        put("deep/b.fake", "odd\n");
        put("c.txt", "c\n");
        put("d.md", "# d\n");
        open("a.fake");
        QTRY_COMPARE_WITH_TIMEOUT(check(), "1 个错误", 20000);
        const int first = pid();
        open("deep/b.fake");
        QTRY_COMPARE(check(), "1 个警告");
        open("c.txt");
        QTRY_COMPARE(check(), QString());
        QCOMPARE(count("start "), 1);
        QCOMPARE(count("textDocument/didOpen"), 2);
        open("a.fake");
        QTRY_COMPARE(check(), "1 个错误");
        QCOMPARE(count("textDocument/didOpen"), 2);

        QTRY_COMPARE(shown(), "bad\n");
        const int saves = count("textDocument/didSave a.fake");
        insert(1, 1, "x");
        QTRY_VERIFY(editor()->property("dirty").toBool());
        QTest::keyClick(win_, Qt::Key_S, Qt::ControlModifier);
        QTRY_VERIFY(!editor()->property("dirty").toBool());
        QTRY_VERIFY(count("textDocument/didSave a.fake") > saves);
        findView();
        view_->forceActiveFocus();
        const int again = count("textDocument/didSave");
        click("editorPage");
        QTRY_VERIFY(count("textDocument/didSave") > again);

        const auto close = [&](const QString& name) {
            QTest::mouseClick(win_, Qt::MiddleButton, {}, middle("editorTab-" + name));
            QTRY_VERIFY(!item("editorTab-" + name) || !item("editorTab-" + name)->isVisible());
        };
        close("a.fake");
        QTRY_COMPARE(count("textDocument/didClose a.fake"), 1);
        QVERIFY(alive(first));
        close("b.fake");
        QTRY_VERIFY(!alive(first));
        QCOMPARE(problem(), QString());
    }

    // 转到定义：同一个文件，别的文件，项目以外的文件。可以返回和再往前，路过的文件自己关闭
    void jumps() {
        put("a.fake", "use near\nuse far\nuse outer\n\ndef near\n");
        put("sub/b 1.fake", QByteArray("-\n").repeated(80) + "  def far\n");
        put("c.txt", "use near\n");
        putOutside("outer", "bad\ndef outer\nuse deeper\n");
        putOutside("inner/deeper.fake", "def deeper\n");
        open("a.fake");
        QTRY_COMPARE_WITH_TIMEOUT(check(), "没有错误", 20000);
        QVERIFY(!item("editorBack")->isVisible());

        // 按住 Ctrl 时名字变成链接，点击转过去
        const QPoint near = placeOf(1, 6);
        QTest::mouseEvent(QTest::MouseMove, win_, Qt::NoButton, Qt::ControlModifier, near - QPoint(1, 0));
        QTest::qWait(30);
        QTest::mouseEvent(QTest::MouseMove, win_, Qt::NoButton, Qt::ControlModifier, near);
        QTRY_COMPARE(ask("document.querySelector('.goto-definition-link')?.textContent ?? ''").toString(), "near");
        shot("language-link");
        QTest::mouseClick(win_, Qt::LeftButton, Qt::ControlModifier, near);
        QTRY_COMPARE(place(), "a.fake 5:5");
        QTRY_VERIFY(item("editorBack")->isVisible());
        QTest::qWait(100);
        click("editorBack");
        QTRY_COMPARE(place(), "a.fake 1:6");
        QTRY_VERIFY(!item("editorBack")->isVisible());
        key(Qt::Key_Right, Qt::AltModifier);
        QTRY_COMPARE(place(), "a.fake 5:5");
        key(Qt::Key_Left, Qt::AltModifier);
        QTRY_COMPARE(place(), "a.fake 1:6");
        key(Qt::Key_Left, Qt::AltModifier);  // 已经在最前面

        // 别的文件。没有打开的只是路过，下次跳转时关闭
        moveTo(2, 6);
        key(Qt::Key_F12);
        QTRY_COMPARE(place(), "sub/b 1.fake 81:7");
        QTRY_VERIFY(ask("editor.getVisibleRanges()[0].startLineNumber").toInt() > 40);
        QCOMPARE(tabs(), QStringList({"a.fake", "b 1.fake*"}));
        QTRY_COMPARE(check(), "没有错误");
        shot("language-jumped");
        key(Qt::Key_Left, Qt::AltModifier);
        QTRY_COMPARE(place(), "a.fake 2:6");

        // 项目以外的：用同一个语言服务器，可以接着跳，但是不检查
        moveTo(3, 6);
        key(Qt::Key_F12);
        QTRY_VERIFY(place().endsWith("outside/outer 2:5"));
        QTRY_COMPARE(tabs(), QStringList({"a.fake", "outer*"}));
        QTRY_COMPARE(count("textDocument/didOpen outer"), 1);
        QTRY_COMPARE(count("textDocument/didClose b 1.fake"), 1);
        QTest::qWait(100);
        QCOMPARE(check(), QString());
        QCOMPARE(marks(), QStringList());
        moveTo(3, 6);
        key(Qt::Key_F12);
        QTRY_VERIFY(place().endsWith("inner/deeper.fake 1:5"));
        QTRY_COMPARE(tabs(), QStringList({"a.fake", "deeper.fake*"}));
        QCOMPARE(count("start "), 1);
        QCOMPARE(check(), QString());
        QTest::qWait(100);
        click("editorBack");
        QTRY_VERIFY(place().endsWith("outside/outer 3:6"));
        QTRY_COMPARE(count("textDocument/didOpen outer"), 2);
        click("editorBack");
        QTRY_COMPARE(place(), "a.fake 3:6");
        key(Qt::Key_Right, Qt::AltModifier);
        key(Qt::Key_Right, Qt::AltModifier);
        QTRY_VERIFY(place().endsWith("inner/deeper.fake 1:5"));

        // 点过标签或者改过的留下。原来的文件关闭以后，返回时再打开
        QTest::mouseClick(win_, Qt::LeftButton, {}, middle("editorTab-deeper.fake"));
        QTRY_COMPARE(tabs(), QStringList({"a.fake", "deeper.fake"}));
        QTest::mouseClick(win_, Qt::LeftButton, {}, middle("editorTab-a.fake"));
        QTRY_VERIFY(place().startsWith("a.fake"));
        moveTo(2, 6);
        key(Qt::Key_F12);
        QTRY_COMPARE(place(), "sub/b 1.fake 81:7");
        insert(1, 1, "x");
        QTRY_COMPARE(tabs(), QStringList({"a.fake", "deeper.fake", "b 1.fake"}));
        key(Qt::Key_Left, Qt::AltModifier);
        QTRY_COMPARE(place(), "a.fake 2:6");
        moveTo(3, 6);
        key(Qt::Key_F12);
        QTRY_VERIFY(place().endsWith("outside/outer 2:5"));
        QTest::mouseClick(win_, Qt::MiddleButton, {}, middle("editorTab-a.fake"));
        QTRY_COMPARE(tabs(), QStringList({"deeper.fake", "b 1.fake", "outer*"}));
        click("editorBack");
        QTRY_COMPARE(place(), "a.fake 3:6");
        QTRY_COMPARE(check(), "没有错误");
        QCOMPARE(count("start "), 1);

        // 没有语言服务器的文件里没有这些
        open("c.txt");
        QTRY_VERIFY(place().startsWith("c.txt"));
        QVERIFY(!ask("Boolean(editor.getAction('editor.action.revealDefinition')?.isSupported())").toBool());
        QCOMPARE(problem(), QString());
        QMetaObject::invokeMethod(editor(), "useTheirs", Q_ARG(QVariant, QVariant::fromValue(files().value(1))));
        QTRY_VERIFY(!editor()->property("dirty").toBool());
    }

    // 引用的列表：没有打开的文件也显示内容，双击打开，看过的不留在内存里
    void references() {
        put("a.fake", "def far\nuse far\n");
        put("sub/b.fake", "-\nuse far here\n");
        putOutside("c.fake", "outside far\n");
        open("a.fake");
        QTRY_COMPARE_WITH_TIMEOUT(check(), "没有错误", 20000);
        const auto rows = [&] { return ask("[...document.querySelectorAll('.reference-zone-widget .ref-tree .monaco-list-row')].map(r => r.textContent)").toStringList(); };
        const auto preview = [&] { return ask("document.querySelector('.reference-zone-widget .preview .view-lines')?.textContent ?? ''").toString(); };
        const auto models = [&] { return ask("monaco.editor.getModels().map(m => m.uri.path.split('/').pop()).sort().join(' ')").toString(); };
        moveTo(2, 6);
        key(Qt::Key_F12, Qt::ShiftModifier);
        QTRY_VERIFY2(rows().filter("use far").size() == 1 && rows().filter(".fake").size() == 3, qPrintable(rows().join(" | ")));
        QCOMPARE(models(), "a.fake");  // 展开以后才读取
        for (int i = 0; i < 3 && rows().filter("here").isEmpty(); ++i) {  // 走到下一个文件，展开它
            key(Qt::Key_Down);
            key(Qt::Key_Right);
            QTest::qWait(150);
        }
        QTRY_VERIFY2(rows().filter("use far here").size() == 1, qPrintable(rows().join(" | ")));
        QCOMPARE(models(), "a.fake b.fake");
        QVERIFY2(!rows().filter(QRegularExpression("^b.fakesub1$")).isEmpty(), qPrintable(rows().join(" | ")));  // 目录相对于项目
        QTest::mouseClick(win_, Qt::LeftButton, {}, inPage("[...document.querySelectorAll('.ref-tree .monaco-list-row')].find(r => r.textContent.includes('here'))"));
        QTRY_VERIFY(preview().contains(QRegularExpression("use.far.here")));
        QVERIFY(ask("monaco.editor.getEditors().filter(e => e.getParentEditor).every(e => e.getOption(monaco.editor.EditorOption.readOnly))").toBool());
        QTest::qWait(200);
        shot("language-references");
        key(Qt::Key_Return);
        QTRY_COMPARE(place(), "sub/b.fake 2:5");
        QTRY_COMPARE(rows(), QStringList());
        QTRY_COMPARE(tabs(), QStringList({"a.fake", "b.fake*"}));
        QTRY_COMPARE(check(), "没有错误");
        insert(1, 1, "bad ");  // 打开以后能修改，也检查
        QTRY_COMPARE(check(), "1 个错误");
        ask("editor.trigger('test', 'undo'); 1");
        QTRY_VERIFY(!editor()->property("dirty").toBool());

        key(Qt::Key_Left, Qt::AltModifier);
        QTRY_COMPARE(place(), "a.fake 2:6");
        key(Qt::Key_F12, Qt::ShiftModifier);
        QTRY_VERIFY(!rows().isEmpty());
        key(Qt::Key_Down);  // 用方向键走到的也显示出来
        key(Qt::Key_Right);
        QTRY_VERIFY(rows().filter("here").size() == 1);
        key(Qt::Key_Down);
        QTRY_VERIFY(preview().contains(QRegularExpression("use.far.here")));
        QCOMPARE(place(), "a.fake 2:6");
        key(Qt::Key_Escape);
        QTRY_COMPARE(rows(), QStringList());
        QTRY_COMPARE(models(), "a.fake b.fake");
        QCOMPARE(problem(), QString());
    }

    // 输入时列出候选，采用以后补上文字，缺少的 include 和括号；提示正在写哪个参数
    void completes() {
        put("a.fake", "first\n\n\n");
        put("c.txt", "wonderful\n\n");
        open("a.fake");
        QTRY_COMPARE_WITH_TIMEOUT(check(), "没有错误", 20000);
        moveTo(2, 1);
        typeKeys("v");
        QTRY_COMPARE(candidates(), QStringList({" value", "•vector"}));
        QTRY_VERIFY(ask("document.querySelector('.suggest-details')?.textContent ?? ''").toString().contains("说明") || count("completionItem/resolve") > 0);
        QTest::qWait(200);
        shot("language-complete");
        const QColor selected = CerdrApi::of(engine_.get())->theme()->property("accentBackground").value<QColor>();
        QCOMPARE(ask("getComputedStyle(document.querySelector('.suggest-widget .monaco-list-row.focused')).backgroundColor").toString(),
                 QString("rgb(%1, %2, %3)").arg(selected.red()).arg(selected.green()).arg(selected.blue()));
        typeKeys("ec");
        QTRY_COMPARE(candidates(), QStringList("•vector"));
        QVERIFY(count("asked 3") > 0);  // 候选不完整，每次输入都重新问
        key(Qt::Key_Return);
        QTRY_COMPARE(shown(), "include vector\nfirst\nstd::vector\n\n");
        QCOMPARE(candidates(), QStringList());
        QTRY_COMPARE(readBeside("text"), shown());
        key(Qt::Key_Z, Qt::ControlModifier);  // 一次撤销，两处都去掉
        QTRY_COMPARE(shown(), "first\nvec\n\n");
        setText("first\n\n\n");

        // 成员：输入“.”就列出。采用函数以后光标在括号里，提示参数
        moveTo(2, 1);
        typeKeys("x.");
        QTRY_COMPARE(candidates().size(), 2);
        QCOMPARE(count("asked 2 ."), 1);
        typeKeys("pu");
        QTRY_COMPARE(candidates(), QStringList("push(int x, int y)"));
        key(Qt::Key_Tab);
        QTRY_COMPARE(shown(), "first\nx.push()\n\n");
        QTRY_COMPARE(hint(), "push(【int x】, int y)");
        typeKeys("1, ");
        QTRY_COMPARE(hint(), "push(int x, 【int y】)");
        QTest::qWait(200);
        shot("language-hint");
        typeKeys("2)");  // 括号已经有了，越过它
        QTRY_COMPARE(shown(), "first\nx.push(1, 2)\n\n");
        QTRY_COMPARE(hint(), "");

        // Esc 收起，Ctrl+I 再列出；没有候选时列出文件里的单词
        moveTo(3, 1);
        typeKeys("v");
        QTRY_COMPARE(candidates().size(), 2);
        key(Qt::Key_Escape);
        QTRY_COMPARE(candidates(), QStringList());
        key(Qt::Key_I, Qt::ControlModifier);
        QTRY_COMPARE(candidates().size(), 2);
        key(Qt::Key_Escape);
        key(Qt::Key_Backspace);
        typeKeys("fi");
        QTRY_COMPARE(candidates(), QStringList("first"));
        key(Qt::Key_Escape);

        // 没有语言服务器的文件，与以前相同
        open("c.txt");
        QTRY_VERIFY(place().startsWith("c.txt"));
        moveTo(2, 1);
        typeKeys("won");
        QTRY_COMPARE(candidates(), QStringList("wonderful"));
        key(Qt::Key_Escape);
        QCOMPARE(problem(), QString());
        for (QObject* f : files()) if (f->property("dirty").toBool()) QMetaObject::invokeMethod(editor(), "useTheirs", Q_ARG(QVariant, QVariant::fromValue(f)));
        QTRY_VERIFY(!editor()->property("dirty").toBool());
    }

    // 编辑器列出的快捷键（Ctrl+F1），每一个都按一遍
    void everyKey() {
        put("a.fake", "use near\nbad\ndef near\n");
        put("b.fake", "def far\n");
        put("c.js", "one two\none\nlast\n");
        put("d.md", "# 标题\n\nsome words\n");
        QSet<QString> listed, used{"Ctrl+Click"};  // 点击在 jumps 中
        const auto use = [&](const QString& keys) {
            for (const QString& k : offered()) listed.insert(k);
            QVERIFY2(offered().contains(keys), qPrintable(keys + " 不在 " + offered().join(" ")));
            used.insert(keys);
            press(keys);
        };
        const auto visible = [&](const QString& what) { return ask("(e => !!e && e.getBoundingClientRect().height > 0 && getComputedStyle(e).visibility !== 'hidden')(document.querySelector('" + what + "'))").toBool(); };
        open("b.fake");
        QTRY_COMPARE_WITH_TIMEOUT(check(), "没有错误", 20000);
        QVERIFY(!offered().contains("Ctrl+PgUp") && !offered().contains("Alt+Left"));  // 用不了的不列
        open("a.fake");
        QTRY_COMPARE(check(), "1 个错误");
        use("Ctrl+PgUp");
        QTRY_VERIFY(place().startsWith("b.fake"));
        use("Ctrl+PgDown");
        QTRY_VERIFY(place().startsWith("a.fake"));

        moveTo(1, 6);
        use("F12");
        QTRY_COMPARE(place(), "a.fake 3:5");
        use("Alt+Left");
        QTRY_COMPARE(place(), "a.fake 1:6");
        use("Alt+Right");
        QTRY_COMPARE(place(), "a.fake 3:5");
        use("Shift+F12");
        QTRY_VERIFY(visible(".reference-zone-widget"));
        press("Esc");
        QTRY_VERIFY(!visible(".reference-zone-widget"));
        moveTo(1, 1);
        use("F8");
        QTRY_COMPARE(place(), "a.fake 2:1");
        QTRY_VERIFY(visible(".marker-widget"));
        press("Esc");
        QTRY_VERIFY(!visible(".marker-widget"));
        moveTo(4, 1);
        use("Ctrl+I");
        QTRY_VERIFY(!candidates().isEmpty());
        press("Esc");
        QTRY_VERIFY(candidates().isEmpty());

        // 没有语言服务器的
        open("c.js");
        QTRY_VERIFY(place().startsWith("c.js"));
        QTRY_VERIFY(!offered().contains("F12") && !offered().contains("F8"));
        moveTo(1, 2);
        use("Ctrl+D");
        QTRY_COMPARE(ask("editor.getSelections().length + editor.getModel().getValueInRange(editor.getSelection())").toString(), "1one");
        press("Ctrl+D");
        QTRY_COMPARE(ask("editor.getSelections().length").toInt(), 2);
        press("Esc");
        moveTo(1, 2);
        use("Alt+Down");
        QTRY_COMPARE(shown(), "one\none two\nlast\n");
        use("Alt+Up");
        QTRY_COMPARE(shown(), "one two\none\nlast\n");
        moveTo(2, 1);
        use("Ctrl+/");
        QTRY_COMPARE(shown(), "one two\n// one\nlast\n");
        use("Ctrl+S");
        QTRY_VERIFY(!editor()->property("dirty").toBool());
        use("Ctrl+F");
        QTRY_VERIFY(visible(".find-widget.visible") && !visible(".find-widget.replaceToggled"));
        press("Esc");
        QTRY_VERIFY(!visible(".find-widget.visible"));
        use("Ctrl+H");
        QTRY_VERIFY(visible(".find-widget.visible.replaceToggled"));
        press("Esc");
        QTRY_VERIFY(!visible(".find-widget.visible"));
        const auto rows = [&] { return ask("[...document.querySelectorAll('.quick-input-widget .monaco-list-row')].length").toInt(); };
        use("Ctrl+G");
        QTRY_VERIFY(visible(".quick-input-widget"));
        typeKeys("3\n");
        QTRY_COMPARE(line(), 3);
        QTRY_VERIFY(!visible(".quick-input-widget"));
        use("F1");
        QTRY_VERIFY(visible(".quick-input-widget") && rows() > 5);
        QTest::qWait(200);
        shot("language-commands");
        press("Esc");
        QTRY_VERIFY(!visible(".quick-input-widget"));
        use("Ctrl+P");
        QTRY_VERIFY(item("fileFinder"));
        press("Ctrl+F1");  // 换成说明，说的仍然是编辑器
        QTRY_VERIFY(item("help") && !item("fileFinder"));
        QCOMPARE(textOf("helpTitle"), "编辑器");
        QTest::qWait(150);
        shot("help-editor");
        press("Esc");
        QTRY_VERIFY(!item("help"));

        // 预览
        CerdrApi::of(engine_.get())->call("file.preview", {{"file", path("d.md")}});
        QTRY_VERIFY(offered().contains("e"));
        QVERIFY(!offered().contains("Ctrl+S") && !offered().contains("Ctrl+H"));
        QTRY_VERIFY(ask("document.getElementById('reader').textContent").toString().contains("some words"));
        use("Ctrl+F");
        QTRY_VERIFY(item("webFind") && item("webFind")->isVisible());
        press("Esc");
        QTRY_VERIFY(!item("webFind") || !item("webFind")->isVisible());
        QTest::qWait(100);
        use("e");
        QTRY_VERIFY(offered().contains("Ctrl+S") && !offered().contains("e"));
        QTRY_VERIFY(ask("editor.hasTextFocus()").toBool());
        use("Ctrl+W");
        QTRY_VERIFY(!tabs().contains("d.md"));
        QCOMPARE(QSet<QString>(listed - used), QSet<QString>());
        QCOMPARE(problem(), QString());
    }

    // 不能检查时说明原因，不显示错误；准备好以后再看就开始检查
    void cannotCheck() {
        install("missing", ".missing", R"("install": "sudo dnf install 某个包")", "cerdr-no-such-program");
        install("needs", ".needs", R"("needs": ["build/made"], "unbuilt": "没有找到 made。")");
        install("sign", ".sign", R"("unbuiltSign": "Failed to import", "unbuilt": "没有找到模块。")");
        put("a.missing", "bad\n");
        put("a.needs", "bad\n");
        put("a.sign", "bad MODULE\n");
        open("a.missing");
        QTRY_COMPARE_WITH_TIMEOUT(check(), "没有安装 cerdr-no-such-program", 20000);
        QCOMPARE(notice(), QString());
        QTest::qWait(100);
        click("editorCheck");
        QTRY_VERIFY(notice().contains("sudo dnf install 某个包"));
        shot("language-missing");
        click("noticeChoice-1");
        QTRY_COMPARE(notice(), QString());

        open("a.needs");
        QTRY_COMPARE(check(), "编译一次以后才能检查");
        QCOMPARE(count("start "), 0);
        QCOMPARE(marks(), QStringList());
        QTest::qWait(100);
        click("editorCheck");
        QTRY_COMPARE(notice(), "没有找到 made。");
        shot("language-unbuilt");
        click("noticeChoice-0");  // 再试一次，还是没有
        QTRY_COMPARE(notice(), QString());
        QTRY_COMPARE(check(), "编译一次以后才能检查");
        findView();
        view_->forceActiveFocus();
        put("build/made", "");
        click("editorPage");  // 编译以后回到编辑器
        QTRY_COMPARE(check(), "1 个错误");

        // 它自己报告没有编译过：其余的错误也不能信
        open("a.sign");
        QTRY_COMPARE(check(), "编译一次以后才能检查");
        QCOMPARE(marks(), QStringList());
        const int first = pid();
        QTest::qWait(100);
        click("editorCheck");
        QTRY_COMPARE(notice(), "没有找到模块。");
        click("noticeChoice-0");  // 重新启动，因为它可能记住了找不到的
        QTRY_VERIFY(pid() != first && !alive(first));
        QTRY_COMPARE(check(), "编译一次以后才能检查");
        // 编译以后回到编辑器，不用手工再试
        findView();
        view_->forceActiveFocus();
        QFile built(dir_.path() + "/fake/built");
        QVERIFY(built.open(QIODevice::WriteOnly));
        click("editorPage");
        QTRY_COMPARE(check(), "1 个错误");
        ask("editor.executeEdits('test', [{ range: new monaco.Range(1, 1, 1, 1), text: 'bad ' }]); 1");
        QTRY_COMPARE(check(), "2 个错误");
        QCOMPARE(problem(), QString());
    }

    // 意外结束以后说明原因，不自己反复启动
    void endsByItself() {
        put("a.fake", "bad\n");
        open("a.fake");
        QTRY_COMPARE_WITH_TIMEOUT(check(), "1 个错误", 20000);
        ask("editor.setValue('bad crash'); 1");
        QTRY_COMPARE(check(), dir_.path() + "/fake/fake-ls 没有运行");
        QCOMPARE(marks(), QStringList());
        findView();
        view_->forceActiveFocus();
        click("editorPage");
        QTest::qWait(300);
        QCOMPARE(count("start "), 1);
        click("editorCheck");
        QTRY_VERIFY2(notice().contains("意外结束了。内存不够了"), qPrintable(notice()));
        ask("editor.setValue('bad bad'); 1");
        click("noticeChoice-0");
        QTRY_COMPARE(check(), "2 个错误");
        QCOMPARE(count("start "), 2);
        ::kill(pid(), SIGKILL);
        QTRY_COMPARE(check(), dir_.path() + "/fake/fake-ls 没有运行");
        QCOMPARE(help(), dir_.path() + "/fake/fake-ls 意外结束了。退出代码 137");
        click("editorCheck");
        QTRY_VERIFY(notice() != "");
        click("noticeChoice-0");
        QTRY_COMPARE(check(), "2 个错误");

        // 后台程序重新启动过：不算意外结束，回到编辑器时自己重新启动
        const int last = pid();
        stopServer();
        QTRY_VERIFY(!alive(last));
        QCOMPARE(check(), QString());
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(!item("disconnected")->isVisible());
        QTRY_VERIFY(editor());
        QTest::qWait(300);
        findView();
        view_->forceActiveFocus();
        click("editorPage");
        QTRY_COMPARE_WITH_TIMEOUT(check(), "2 个错误", 20000);
        QVERIFY(pid() != last);
        QCOMPARE(problem(), QString());
    }

    // 看不见一段时间以后结束，再看时重新启动。有没保存的修改时网页还在，语言服务器也结束
    void stopsWhenHidden() {
        put("a.fake", "bad\n");
        open("a.fake");
        QTRY_COMPARE_WITH_TIMEOUT(check(), "1 个错误", 20000);
        const QString here = current();
        QPointer<QQuickItem> page = item("editorPage");
        page->setProperty("releaseAfter", 200);
        run("cat");
        const QString other = current();
        const auto hidden = [&] {
            const int running = pid();
            workspace(other)->select();
            QTRY_VERIFY(!alive(running));
        };
        hidden();
        QTRY_VERIFY(!page->property("ready").toBool());
        workspace(here)->select();
        QTRY_COMPARE_WITH_TIMEOUT(check(), "1 个错误", 20000);
        QCOMPARE(count("start "), 2);
        ask("editor.setValue('bad bad'); 1");
        QTRY_COMPARE(check(), "2 个错误");
        QTRY_VERIFY(editor()->property("dirty").toBool());
        hidden();
        QVERIFY(page->property("ready").toBool());
        workspace(here)->select();
        QTRY_COMPARE(check(), "2 个错误");
        QCOMPARE(count("start "), 3);
        QCOMPARE(problem(), QString());
        // 网页意外结束以后也重新启动
        const int before = pid();
        ::kill(page->property("view").value<QQuickItem*>()->property("renderProcessPid").toInt(), SIGKILL);
        QTRY_COMPARE_WITH_TIMEOUT(count("start "), 4, 20000);
        QTRY_VERIFY(!alive(before));
        QTRY_COMPARE_WITH_TIMEOUT(check(), "2 个错误", 20000);
        // 窗口关闭时立即结束，重新打开以后再启动
        const int last = pid();
        engine_.reset();
        QTRY_VERIFY(!alive(last));
        openWindow();
        QTRY_COMPARE_WITH_TIMEOUT(check(), "2 个错误", 20000);
        QCOMPARE(problem(), QString());
    }

    // 对比时，右边是自己的内容，同样有波浪线
    void whileComparing() {
        put("a.fake", "bad\nfine\n");
        open("a.fake");
        QTRY_COMPARE_WITH_TIMEOUT(check(), "1 个错误", 20000);
        insert(1, 1, "bad ");
        QTRY_COMPARE(check(), "2 个错误");
        put("a.fake", "bad\nother\n");
        QTRY_VERIFY(notice().contains("别处改过了"));
        QTest::qWait(100);
        click("noticeChoice-0");
        QTRY_COMPARE(ask("document.querySelectorAll('#comparison .squiggly-error').length").toInt(), 2);
        click("editorCheck");
        QTRY_VERIFY(ask("document.querySelector('#comparison .marker-widget')?.textContent ?? ''").toString().contains("bad 不对"));
        QCOMPARE(problem(), QString());
    }

    // 真正的 clangd：没有编译过时不显示错误，有编译选项以后检查，说明一个函数
    void clangd() {
        if (QStandardPaths::findExecutable("clangd").isEmpty()) QSKIP("没有安装 clangd");
        put("src/Add.h", "#pragma once\n// 两个数相加\nint add(int a, int b);\n");
        put("src/Main 1.cpp", "#include \"Add.h\"\nint main() { return add(1, 2); }\n");
        open("src/Main 1.cpp");
        QTRY_COMPARE_WITH_TIMEOUT(check(), "编译一次以后才能检查", 20000);
        const QByteArray file = path("src/Main 1.cpp").toUtf8();
        put("build/compile_commands.json", "[{\"directory\": \"" + path("build").toUtf8() + "\", \"file\": \"" + file +
            "\", \"arguments\": [\"c++\", \"-std=c++20\", \"-c\", \"" + file + "\"]}]");
        findView();
        view_->forceActiveFocus();
        click("editorPage");
        QTRY_COMPARE_WITH_TIMEOUT(check(), "没有错误", 20000);
        hover(2, 22);
        QTRY_VERIFY2_WITH_TIMEOUT(words().contains("两个数相加") && words().contains("int add(int a, int b)"), qPrintable(words()), 10000);
        shot("language-clangd-hover");
        ask("editor.setValue(editor.getValue().replace('add(1', 'sub(1')); 1");
        QTRY_VERIFY2_WITH_TIMEOUT(check().startsWith("1 个错误"), qPrintable(check()), 10000);
        QVERIFY2(marks().filter(QRegularExpression("^2:21-24 .*sub")).size() == 1, qPrintable(marks().join('\n')));
        QVERIFY(QDir(path("")).entryList({".cache"}, QDir::Dirs | QDir::Hidden).isEmpty() && QFile::exists(path("build/.cache")));  // git 看不到索引
        // 头文件在别处改过，回到编辑器时重新检查
        findView();
        view_->forceActiveFocus();
        put("src/Add.h", "#pragma once\nint sub(int a, int b);\n");
        click("editorPage");
        QTRY_COMPARE_WITH_TIMEOUT(check(), "没有错误", 10000);
        shot("language-clangd");

        // 补全，参数提示和缺少的 #include。先打开一次用到 Square 的文件，clangd 才认识它。不用标准库：它只在空闲时读，很忙时要等很久
        put("src/Square.h", "#pragma once\nstruct Square { int side; };\n");
        put("src/Use.cpp", "#include \"Square.h\"\nSquare one;\n");
        open("src/Use.cpp");
        QTRY_VERIFY(place().startsWith("src/Use.cpp"));
        QTRY_COMPARE_WITH_TIMEOUT(check(), "没有错误", 10000);
        open("src/Main 1.cpp");
        QTRY_VERIFY(place().startsWith("src/Main 1.cpp"));
        setText("#include \"Add.h\"\n\nint main() {\n\n}\n");
        moveTo(4, 1);
        typeKeys("su");
        QTRY_VERIFY2_WITH_TIMEOUT(candidates().value(0).startsWith(" sub"), qPrintable(candidates().join(" | ")), 10000);
        shot("language-clangd-complete");
        key(Qt::Key_Return);
        QTRY_VERIFY2(shown().contains("\nsub()\n"), qPrintable(shown()));
        QTRY_COMPARE_WITH_TIMEOUT(hint(), "sub(【int a】, int b) -> int", 5000);
        typeKeys("1, 2);\nSquar");
        QTRY_VERIFY2_WITH_TIMEOUT(candidates().value(0).startsWith("•Square"), qPrintable(candidates().join(" | ")), 10000);
        key(Qt::Key_Return);
        QTRY_VERIFY2(shown().contains("#include \"Square.h\"\n") && shown().contains("sub(1, 2);\nSquare\n"), qPrintable(shown()));
        setText("#include \"Add.h\"\nint main() { return sub(1, 2); }\n");
        QTRY_COMPARE_WITH_TIMEOUT(check(), "没有错误", 10000);

        // 转到头文件，再转到标准库的头文件：它没有扩展名，着色和跳转照样可以
        moveTo(2, 22);
        key(Qt::Key_F12);
        QTRY_COMPARE_WITH_TIMEOUT(place(), "src/Add.h 2:5", 10000);
        key(Qt::Key_Left, Qt::AltModifier);
        QTRY_COMPARE(place(), "src/Main 1.cpp 2:22");
        const auto name = [&] { return place().section(' ', 0, -2).section('/', -1); };
        insert(1, 1, "#include <vector>\nstd::vector<int> all;错\n");
        QTRY_VERIFY2_WITH_TIMEOUT(check().contains("个错误"), qPrintable(check()), 15000);
        ask("editor.setValue(editor.getValue().replace('错', '')); 1");
        QTRY_COMPARE_WITH_TIMEOUT(check(), "没有错误", 15000);  // 这时它已经读过新的内容
        moveTo(1, 12);
        key(Qt::Key_F12);
        QTRY_COMPARE_WITH_TIMEOUT(name(), "vector（只读）", 15000);
        QCOMPARE(ask("editor.getModel().getLanguageId()").toString(), "cpp");
        QCOMPARE(check(), QString());
        const int at = ask("editor.getModel().findMatches('bits/stl_vector.h', false, false, true, null, false)[0].range.startLineNumber").toInt();
        QTRY_VERIFY(editor()->property("current").value<QObject*>()->property("server").toString() != "");
        QTest::qWait(500);  // 等它读完
        moveTo(at, 14);
        key(Qt::Key_F12);
        QTRY_COMPARE_WITH_TIMEOUT(name(), "stl_vector.h（只读）", 15000);
        shot("language-clangd-header");
        QCOMPARE(problem(), QString());
    }

    void qmlls() {
        if (QStandardPaths::findExecutable("qmlls").isEmpty()) QSKIP("没有安装 qmlls");
        put("Main.qml", "import QtQuick\nItem {\n    width: 3\n    Text { text: \"a\" }\n}\n");
        put("Small.qml", "import QtQuick\nText {\n    property int far: 1\n}\n");
        put("Other.qml", "import QtQuick\nimport NoSuchModule\nThing { width: 3 }\n");
        open("Main.qml");
        QTRY_COMPARE_WITH_TIMEOUT(check(), "没有错误", 20000);
        insert(3, 1, "    nothing: 5\n");
        QTRY_VERIFY2_WITH_TIMEOUT(check().startsWith("1 个"), qPrintable(check()), 10000);
        QVERIFY2(marks().value(0).startsWith("3:"), qPrintable(marks().join('\n')));
        shot("language-qmlls");
        ask("editor.setValue('import QtQuick\\nItem {\\n    Small { id: one }\\n    width: one.far\\n}\\n'); 1");
        QTRY_COMPARE_WITH_TIMEOUT(check(), "没有错误", 10000);
        moveTo(4, 17);
        key(Qt::Key_F12);
        QTRY_VERIFY2_WITH_TIMEOUT(place().startsWith("Small.qml 3:"), qPrintable(place()), 10000);
        key(Qt::Key_Left, Qt::AltModifier);
        QTRY_COMPARE(place(), "Main.qml 4:17");
        ask("editor.setPosition({ lineNumber: 4, column: 100 }); 1");
        typeKeys("\nanchors.fi");
        QTRY_VERIFY2_WITH_TIMEOUT(candidates().value(0).startsWith("fill"), qPrintable(candidates().join(" | ")), 10000);
        key(Qt::Key_Return);
        QTRY_VERIFY(shown().contains("anchors.fill\n"));
        open("Other.qml");
        QTRY_COMPARE_WITH_TIMEOUT(check(), "编译一次以后才能检查", 10000);
        QCOMPARE(marks(), QStringList());
        QCOMPARE(problem(), QString());
    }

    // 平时跳过。查看一个文件检查的结果和用的时间：设置 CERDR_TEST_DOCUMENT=<文件>
    void otherFile() {
        const QString file = qEnvironmentVariable("CERDR_TEST_DOCUMENT");
        if (file.isEmpty()) QSKIP("没有设置 CERDR_TEST_DOCUMENT");
        CerdrApi::of(engine_.get())->call("text.edit", {{"file", file}});
        QTRY_VERIFY_WITH_TIMEOUT(check() != "", 20000);
        QElapsedTimer timer;
        timer.start();
        QTRY_VERIFY_WITH_TIMEOUT(check() != "正在检查…", 30000);
        qInfo().noquote() << check() << help() << timer.elapsed() << "毫秒" << marks().mid(0, 5).join('\n');
        QTest::qWait(300);
        shot("language-other");
    }
};

CERDR_TEST_MAIN(LanguageTest)
#include "language_test.moc"
