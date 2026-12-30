// 编辑器里的语法检查：波浪线、原因、说明和错误的数量，语言服务器什么时候启动和结束，不能检查时怎样说明。
// 用一个假的语言服务器，最后用真正的 clangd 和 qmlls 各检查一遍，没有安装时跳过。
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStandardPaths>
#include <csignal>

#include "window_test.h"

namespace {
// 每个 bad 是错误，odd 是警告，MODULE 表示项目没有编译过（有了文件 built 以后不算），crash 使它意外结束。收到的方法依次记在 log 中；
// 它知道的内容写进 text，用来检查传过去的修改对不对。要等到 configuration 的应答以后才检查
const char* const kServer = R"PY(#!/usr/bin/python3 -I
import json, os, re, sys
from urllib.parse import unquote
here = os.path.dirname(os.path.abspath(sys.argv[0]))
def note(line):
    with open(here + "/log", "a") as f: f.write(line + "\n")
note(f"start {os.getpid()} {os.getcwd()}")
def send(**m):
    b = json.dumps({"jsonrpc": "2.0", **m}).encode()
    sys.stdout.buffer.write(b"Content-Length: %d\r\n\r\n" % len(b) + b); sys.stdout.buffer.flush()
texts, configured = {}, False
def units(s): return len(s.encode("utf-16-le")) // 2
def offset(text, at):
    lines = text.split("\n")
    line = lines[at["line"]].encode("utf-16-le")[:2 * at["character"]].decode("utf-16-le")
    return sum(len(l) + 1 for l in lines[:at["line"]]) + len(line)
def check(uri):
    text, version = texts[uri]
    with open(here + "/text", "w", newline="") as f: f.write(text)
    if "crash" in text: sys.exit("内存不够了")
    if not configured: return
    found = []
    for y, line in enumerate(text.split("\n")):
        for m in re.finditer("bad|odd|MODULE", line):
            if m[0] == "MODULE" and os.path.exists(here + "/built"): continue
            x = units(line[:m.start()])
            found.append({"range": {"start": {"line": y, "character": x}, "end": {"line": y, "character": x + units(m[0])}},
                          "severity": 1 if m[0] == "bad" else 2,
                          "message": "Failed to import X" if m[0] == "MODULE" else f"第 {y + 1} 行的 {m[0]} 不对"})
    send(method="textDocument/publishDiagnostics", params={"uri": uri, "version": version, "diagnostics": found})
while True:
    n = 0
    while (l := sys.stdin.buffer.readline().strip()):
        if l.lower().startswith(b"content-length:"): n = int(l.split(b":")[1])
    if not n: break
    m = json.loads(sys.stdin.buffer.read(n)); method, p = m.get("method", "应答"), m.get("params") or {}
    uri = (p.get("textDocument") or {}).get("uri", "")
    note(method + (" " + unquote(uri).rsplit("/", 1)[1] if uri else ""))
    if method == "initialize":
        note("root " + str(p["rootUri"] and unquote(p["rootUri"])))
        send(id=m["id"], result={"capabilities": {"textDocumentSync": {"openClose": True, "change": 2}, "hoverProvider": True}})
    elif method == "initialized": send(id="q", method="workspace/configuration", params={"items": [{"section": "x"}]})
    elif method == "应答" and m["id"] == "q":
        configured = m["result"] == [None]
        for u in texts: check(u)
    elif method == "textDocument/didOpen":
        texts[uri] = p["textDocument"]["text"], p["textDocument"]["version"]; note("language " + p["textDocument"]["languageId"]); check(uri)
    elif method == "textDocument/didChange":
        text = texts[uri][0]
        for c in p["contentChanges"]:
            if "range" not in c: text = c["text"]
            else: text = text[:offset(text, c["range"]["start"])] + c["text"] + text[offset(text, c["range"]["end"]):]
        texts[uri] = text, p["textDocument"]["version"]; check(uri)
    elif method == "textDocument/didClose": del texts[uri]
    elif method == "textDocument/hover":
        line = texts[uri][0].split("\n")[p["position"]["line"]]
        word = next((w[0] for w in re.finditer(r"\w+", line) if w.start() <= p["position"]["character"] <= w.end()), "")
        send(id=m["id"], result={"contents": {"kind": "markdown", "value": f"**说明**：`{word}`"}} if word else None)
)PY";
}  // namespace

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

    // 把鼠标停在一个字上
    void hover(int line, int column) {
        const QVariantList at = ask(QStringLiteral("(() => { const p = editor.getScrolledVisiblePosition({ lineNumber: %1, column: %2 }), r = editor.getDomNode().getBoundingClientRect();"
                                                   "return [r.x + p.left + 3, r.y + p.top + p.height / 2] })()").arg(line).arg(column)).toList();
        const QPoint to = item("editorPage")->mapToScene({at.value(0).toDouble(), at.value(1).toDouble()}).toPoint();
        QTest::mouseMove(win_, to - QPoint(1, 0));
        QTest::qWait(30);
        QTest::mouseMove(win_, to);
    }
    QString words() { return ask("[...document.querySelectorAll('.monaco-hover')].map(h => h.textContent).join('|')").toString(); }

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
            QFile f(dir_.path() + "/fake/fake-ls");
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write(kServer) > 0 && f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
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
        QTRY_VERIFY(!alive(running));  // 关闭编辑器以后没有留下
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
        QCOMPARE(problem(), QString());
    }

    void qmlls() {
        if (QStandardPaths::findExecutable("qmlls").isEmpty()) QSKIP("没有安装 qmlls");
        put("Main.qml", "import QtQuick\nItem {\n    width: 3\n    Text { text: \"a\" }\n}\n");
        put("Other.qml", "import QtQuick\nimport NoSuchModule\nThing { width: 3 }\n");
        open("Main.qml");
        QTRY_COMPARE_WITH_TIMEOUT(check(), "没有错误", 20000);
        insert(3, 1, "    nothing: 5\n");
        QTRY_VERIFY2_WITH_TIMEOUT(check().startsWith("1 个"), qPrintable(check()), 10000);
        QVERIFY2(marks().value(0).startsWith("3:"), qPrintable(marks().join('\n')));
        shot("language-qmlls");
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
