// 自带的笔记：每个 worktree 一份，预览和编辑，自动保存，在别处改过，编辑用的几个按钮。
#include <QClipboard>
#include <QDesktopServices>
#include <QDirIterator>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>

#include "window_test.h"

class NoteTest : public WindowTest {
    Q_OBJECT
    CerdrApi* api() const { return CerdrApi::of(engine_.get()); }
    QQuickItem* note() const {  // 别的工作区里的不算
        QQuickItem* n = item("note");
        return n && n->isVisible() ? n : nullptr;
    }
    QQuickItem* box() const { return item("noteText"); }
    bool shown(const char* name) const { return item(name) && item(name)->isVisible(); }
    QString text() const { return note() ? note()->findChild<QQuickItem*>("noteText")->property("text").toString() : "没有笔记"; }
    QString path() const { return note() ? note()->property("file").toString() : QString(); }
    QString file() const { return contentOf(path()); }
    static QString contentOf(const QString& path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : "没有这个文件";
    }
    void put(const QString& content) const {
        QDir().mkpath(QFileInfo(path()).path());
        QFile f(path());
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write(content.toUtf8()) >= 0);
    }
    void open() {
        api()->open("note");
        QTRY_VERIFY(note() && note()->property("loaded").toBool());
        QTRY_VERIFY(note()->hasActiveFocus());
    }
    void close() {
        clickBar("note", "closePanel");
        QTRY_VERIFY(!note());
        QVERIFY(question().isEmpty());
    }
    void key(int k, Qt::KeyboardModifiers m = {}) { QTest::keyClick(win_, Qt::Key(k), m); }
    void write(const QString& s) {
        for (QChar c : s) c == '\n' ? key(Qt::Key_Return) : QTest::keyClick(win_, c.toLatin1());
    }
    void edit() {  // 预览时按 e，网页可能还没有准备好
        key(Qt::Key_E);
        QTRY_VERIFY(shown("noteText") && box()->hasActiveFocus());
    }
    QString page(const QString& code) { return askPage("notePage", code).toString().trimmed(); }
    QString preview() { return shown("notePage") ? page("document.getElementById('reader').textContent") : "没有预览"; }
    QUrl opened_;  // 最近一次用系统的程序打开的
    QUrl place() {  // 点击“打开所在位置”打开的
        opened_ = QUrl();
        QDesktopServices::setUrlHandler("file", this, "openedUrl");
        clickBar("note", "showFile");
        for (int i = 0; i < 100 && opened_.isEmpty(); ++i) QTest::qWait(20);
        QDesktopServices::unsetUrlHandler("file");
        return opened_;
    }
    QString trouble() const { return shown("noticeText") ? textOf("noticeText") : QString(); }

public slots:
    void openedUrl(const QUrl& url) { opened_ = url; }

private slots:
    void init() {
        if (!engine_) openWindow();
        QTRY_VERIFY(!current().isEmpty());
        const QString before = current();
        workspaces_->create({{"folder", QDir::currentPath()}});
        QTRY_VERIFY(current() != before);
        QTRY_VERIFY(findView());
    }
    void cleanup() {
        if (!engine_) return;
        if (QTest::currentTestFailed()) qWarning().noquote() << "笔记：" << text().left(200) << "文件：" << file().left(200) << trouble() << problem();
        QDir(dir_.path() + "/state/mod-data").removeRecursively();
        for (const QString& id : order())
            if (order().size() > 1) api()->link()->request("workspace.close", {{"workspace", id}}, nullptr), QTest::qWait(100);
    }

    // 从空白开始写，自动保存，再次打开时是预览
    void writeAndRead() {
        open();
        QVERIFY(shown("noteHint") && !shown("noteText") && !shown("notePage") && !shown("noteMode"));
        QVERIFY(!item("notePage") || !note()->findChild<QQuickItem*>("notePage")->property("view").value<QQuickItem*>());  // 没有启动网页
        QVERIFY2(path().startsWith(dir_.path() + "/state/mod-data/note/cerdr-") && path().endsWith("/note.md"), qPrintable(path()));
        QVERIFY(!QFileInfo::exists(QFileInfo(path()).path()));
        shot("note-empty");
        edit();
        QCOMPARE(text(), QString());  // 按下的 e 没有写进去
        write("# title\n\nsome **bold** e\n");
        QCOMPARE(file(), QString("没有这个文件"));
        QTRY_COMPARE(file(), QString("# title\n\nsome **bold** e\n"));  // 没有做任何事，自动保存
        shot("note-edit");
        write("last");
        key(Qt::Key_Escape);  // 立即保存，不等一秒
        QTRY_COMPARE_WITH_TIMEOUT(file(), QString("# title\n\nsome **bold** e\nlast"), 700);
        QTRY_VERIFY_WITH_TIMEOUT(preview().contains("last"), 10000);
        QCOMPARE(page("document.querySelector('#reader h1').textContent"), QString("title"));
        QCOMPARE(page("document.querySelector('#reader strong').textContent"), QString("bold"));
        QTRY_VERIFY(textOf("barTitle") != "");
        QTest::qWait(200);
        shot("note-preview");
        // 在终端里按 e，再点击预览，仍然是预览
        findView();
        view_->forceActiveFocus();
        QTest::keyClick(win_, 'e');
        QTest::keyClick(win_, Qt::Key_Backspace);
        click("notePage");
        QTest::qWait(500);
        QVERIFY(shown("notePage") && !shown("noteText"));
        // 键盘在网页里，按 e 仍然能编辑；写完马上关闭，不询问，也不会丢
        edit();
        key(Qt::Key_End, Qt::ControlModifier);
        write("+");
        close();
        QTRY_VERIFY(findView());
        open();
        QTRY_VERIFY_WITH_TIMEOUT(preview().contains("last+"), 10000);
        QVERIFY(!shown("noteText"));
        // 点击按钮切换；标题栏上能复制路径
        findView();
        view_->forceActiveFocus();
        click("noteMode");
        QTRY_VERIFY(shown("noteText") && box()->hasActiveFocus());  // 点击以后就能输入
        click("noteMode");
        QTRY_VERIFY(shown("notePage"));
        clickBar("note", "copyFile");
        QTRY_COMPARE(QGuiApplication::clipboard()->text(), path());
        // 只能打开一个
        api()->open("note");
        QTest::qWait(200);
        int open = 0;
        for (QQuickItem* n : items("note")) open += n->isVisible();
        QCOMPARE(open, 1);
        // 空白时点击任何地方都能开始写
        note()->findChild<QQuickItem*>("noteText")->setProperty("text", "");
        QTRY_VERIFY(shown("noteHint"));
        findView();
        view_->forceActiveFocus();
        click("noteHint");
        QTRY_VERIFY(shown("noteText") && box()->hasActiveFocus());
    }

    // 关闭窗口时立即保存，再打开时是预览
    void closeWindow() {
        open();
        const QString at = path();
        edit();
        write("before leaving");
        engine_.reset();
        QTRY_COMPARE(contentOf(at), QString("before leaving"));
        openWindow();
        QTRY_VERIFY_WITH_TIMEOUT(note() && note()->property("loaded").toBool(), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(preview().contains("before leaving"), 10000);
        QVERIFY(!shown("noteText"));
        QTRY_VERIFY(view_ || findView());
    }

    // 全部删除以后没有文件，也没有预览
    void emptied() {
        open();
        put("something\n");
        QTRY_VERIFY_WITH_TIMEOUT(preview().contains("something"), 10000);
        edit();
        key(Qt::Key_A, Qt::ControlModifier);
        key(Qt::Key_Delete);
        QTRY_COMPARE(file(), QString("没有这个文件"));
        const QString folder = QFileInfo(path()).path(), above = QFileInfo(folder).path();
        QTRY_VERIFY(!QFileInfo::exists(folder));  // 目录空了，一起删除
        key(Qt::Key_Escape);
        QTRY_VERIFY(shown("noteHint") && !shown("notePage"));
        QCOMPARE(place(), QUrl::fromLocalFile(above));
        item("note")->property("focusItem").value<QQuickItem*>()->forceActiveFocus();
        QTRY_VERIFY(note()->hasActiveFocus());
        // 再写时重新建立；别的程序删除以后，这里也变空
        edit();
        write("again");
        key(Qt::Key_Escape);
        QTRY_COMPARE(file(), QString("again"));
        QCOMPARE(place(), QUrl::fromLocalFile(folder));
        // 里面还有别的东西时留着
        QFile picture(folder + "/picture.png");
        QVERIFY(picture.open(QIODevice::WriteOnly));
        edit();
        key(Qt::Key_A, Qt::ControlModifier);
        key(Qt::Key_Delete);
        key(Qt::Key_Escape);
        QTRY_COMPARE(file(), QString("没有这个文件"));
        QCOMPARE(place(), QUrl::fromLocalFile(folder));
        put("x\n");
        QTRY_COMPARE(text(), QString("x\n"));
        put("y\n");  // 不到一秒就建立又删除时发现不了：每秒只查看一次，两次都没有这个文件
        QTRY_COMPARE(text(), QString("y\n"));
        QFile::remove(path());
        QTRY_VERIFY(shown("noteHint"));
        QVERIFY(trouble().isEmpty());
        // 撤销不能退回到打开之前的空白，否则会删掉整个笔记
        put("keep me\n");
        QTRY_COMPARE(text(), QString("keep me\n"));
        close();
        open();
        QTRY_COMPARE(text(), QString("keep me\n"));
        QTRY_VERIFY_WITH_TIMEOUT(preview().contains("keep me"), 10000);
        edit();
        for (int i = 0; i < 5; ++i) key(Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(text(), QString("keep me\n"));
    }

    // 别的程序（例如 AI）写了笔记
    void changedElsewhere() {
        open();
        put("one\n\ntwo\n\nthree\n");
        QTRY_VERIFY_WITH_TIMEOUT(preview().contains("three"), 10000);
        put("one\n\ntwo\n\nthree\n\nfrom claude\n");
        QTRY_VERIFY(preview().contains("from claude"));
        // 正在编辑，但没有没保存的修改：换成新的，光标还在原来的那一行
        edit();
        box()->setProperty("cursorPosition", 5);  // two 的前面
        put("zero\n\none\n\ntwo\n\nthree\n\nfrom claude\n");
        QTRY_COMPARE(text(), QString("zero\n\none\n\ntwo\n\nthree\n\nfrom claude\n"));
        write(">");
        QCOMPARE(text(), QString("zero\n\none\n\n>two\n\nthree\n\nfrom claude\n"));
        // 两边都改了：不覆盖，由用户选择
        put("theirs\n");
        QTRY_VERIFY(trouble().contains("在别处改过"));
        write("x");
        QTest::qWait(1300);
        QCOMPARE(file(), QString("theirs\n"));
        shot("note-changed");
        // 关闭前要询问
        clickBar("note", "closePanel");
        QTRY_VERIFY(question().contains("笔记还没有保存"));
        key(Qt::Key_Escape);
        QTRY_VERIFY(question().isEmpty());
        click("noticeChoice-1");
        QTRY_COMPARE(file(), QString("zero\n\none\n\n>xtwo\n\nthree\n\nfrom claude\n"));
        QTRY_VERIFY(trouble().isEmpty());
        // 使用别处的
        box()->forceActiveFocus();
        write("y");
        put("theirs again\n");
        QTRY_VERIFY(trouble().contains("在别处改过"));
        click("noticeChoice-0");
        QTRY_COMPARE(text(), QString("theirs again\n"));
        QTRY_VERIFY(trouble().isEmpty());
        QTest::qWait(1200);
        QCOMPARE(file(), QString("theirs again\n"));
    }

    // 不能保存时说明原因，内容留着
    void cannotSave() {
        open();
        const QString folder = QFileInfo(path()).path();
        QDir().mkpath(QFileInfo(folder).path());
        QFile block(folder);  // 应该是目录的地方有一个文件
        QVERIFY(block.open(QIODevice::WriteOnly));
        edit();
        write("precious");
        QTRY_VERIFY(!trouble().isEmpty());
        QCOMPARE(text(), QString("precious"));
        clickBar("note", "closePanel");
        QTRY_VERIFY(question().contains("笔记还没有保存"));
        key(Qt::Key_Escape);
        QTRY_VERIFY(question().isEmpty());
        QVERIFY(block.remove());
        box()->forceActiveFocus();
        write("!");
        QTRY_COMPARE(file(), QString("precious!"));
        QTRY_VERIFY(trouble().isEmpty());  // 写好以后窗口才得知
    }

    // 粘贴的图片存在笔记旁边，插入一行；文字照常粘贴
    void pastesImages() {
        QImage red(80, 40, QImage::Format_RGB32), blue(30, 30, QImage::Format_RGB32);
        red.fill(QColor("#e53935"));
        blue.fill(QColor("#1e88e5"));
        open();
        edit();
        write("a\n");
        copyImage(red);
        key(Qt::Key_V, Qt::ControlModifier);
        static const QRegularExpression one("^a\n!\\[图片\\]\\((images/\\d{8}-\\d{6}\\.png)\\)$");
        QTRY_VERIFY2(one.match(text()).hasMatch(), qPrintable(text()));
        const QString folder = QFileInfo(path()).path(), first = folder + "/" + one.match(text()).captured(1);
        QCOMPARE(QImage(first).convertToFormat(red.format()), red);
        const QString before = text();
        QTRY_COMPARE(file(), before);  // 自动保存
        key(Qt::Key_Escape);
        QTRY_COMPARE_WITH_TIMEOUT(page("document.querySelector('#reader img')?.naturalWidth"), QString("80"), 10000);
        shot("note-image");
        // 撤销只去掉那一行，图片留下
        edit();
        key(Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(text(), QString("a\n"));
        QVERIFY(QFileInfo::exists(first));
        // 文件管理器里复制的两个文件，原来的不动
        const QString from = dir_.path() + "/图 片.PNG", other = dir_.path() + "/b.png";
        QVERIFY(red.save(from, "PNG") && blue.save(other));
        copyFiles({from, other});
        key(Qt::Key_End, Qt::ControlModifier);
        key(Qt::Key_V, Qt::ControlModifier);
        QTRY_COMPARE(text().count("![图片](images/"), 2);
        QCOMPARE(text().count('\n'), 2);
        QCOMPARE(QDir(folder + "/images").entryList(QDir::Files).size(), 3);
        QVERIFY(QFileInfo::exists(from) && QFileInfo::exists(other));
        // 文字，以及表格软件复制的文字，它同时带有画出来的图片
        key(Qt::Key_A, Qt::ControlModifier);
        QGuiApplication::clipboard()->setText("words");
        key(Qt::Key_V, Qt::ControlModifier);
        QTRY_COMPARE(text(), QString("words"));
        copyImage(red, "1\t2");
        key(Qt::Key_V, Qt::ControlModifier);
        QTRY_COMPARE(text(), QString("words1\t2"));
        // 粘贴以后马上回到预览，图片还没有存完，也不会丢
        copyImage(red);
        QMetaObject::invokeMethod(note(), "paste");  // 按键之间会处理别的事，图片就存完了
        QMetaObject::invokeMethod(note(), "read");
        QVERIFY(!text().contains("![") && !shown("noteText"));
        QTRY_VERIFY(file().startsWith("words1\t2![图片](images/"));
        QTRY_COMPARE_WITH_TIMEOUT(page("document.querySelector('#reader img')?.naturalWidth"), QString("80"), 10000);
        edit();
        key(Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(text(), QString("words1\t2"));
        // 按钮也一样，不会连刚输入的字一起撤销
        write("z");
        click("noteTool-0");
        QTRY_COMPARE(text(), QString("words1\t2z****"));
        key(Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(text(), QString("words1\t2z"));
        key(Qt::Key_Z, Qt::ControlModifier);
        QTRY_COMPARE(text(), QString("words1\t2"));
        // 不能保存时说明原因，不插入
        QVERIFY(QDir(folder + "/images").removeRecursively());
        QFile block(folder + "/images");
        QVERIFY(block.open(QIODevice::WriteOnly));
        copyImage(blue);
        key(Qt::Key_V, Qt::ControlModifier);
        QTRY_VERIFY2(trouble().contains("无法保存图片"), qPrintable(trouble()));
        QCOMPARE(text(), QString("words1\t2"));
        shot("note-image-failed");
        click("noticeChoice-0");
        QTRY_VERIFY(trouble().isEmpty());
    }

    // 同一个 worktree 的工作区是同一份，别的目录是另一份；终端进入别的 worktree 时跟着换
    void perWorktree() {
        const QString repo = dir_.path() + "/repo";
        QVERIFY(QDir().mkpath(repo + "/src"));
        QProcess git;
        git.setWorkingDirectory(repo);
        for (const QStringList& a : {QStringList{"init", "-b", "main"}, {"-c", "user.name=t", "-c", "user.email=t@t", "commit", "--allow-empty", "-m", "1"}, {"worktree", "add", "../side"}}) {
            git.start("git", a);
            QVERIFY(git.waitForFinished() && git.exitCode() == 0);
        }
        const auto enter = [&](const QString& folder) {
            const QString before = current();
            workspaces_->create({{"folder", folder}});
            QTRY_VERIFY(current() != before && findView());
        };
        enter(repo);
        open();
        const QString first = current(), main = path();
        QVERIFY2(main.contains("/repo-"), qPrintable(main));
        edit();
        write("main note");
        enter(repo + "/src");  // 切换工作区，立即保存
        QTRY_COMPARE_WITH_TIMEOUT(contentOf(main), QString("main note"), 700);
        open();
        QCOMPARE(path(), main);
        QTRY_COMPARE(text(), QString("main note"));
        edit();
        key(Qt::Key_End, Qt::ControlModifier);
        write(" 2");
        workspace(first)->select();
        QTRY_VERIFY(shown("noteText"));  // 仍在编辑
        QTRY_COMPARE(text(), QString("main note 2"));  // 在另一处写的
        // 终端进入另一个 worktree
        box()->forceActiveFocus();
        write("3");
        findView();
        view_->forceActiveFocus();
        type("cd ../side\r");
        QTRY_VERIFY(path().contains("/side-"));
        QTRY_VERIFY(shown("noteHint") && !shown("noteText"));  // 换过去时是预览，键盘还在终端里
        QVERIFY(view_->hasActiveFocus());
        QTRY_COMPARE(text(), QString());
        QCOMPARE(contentOf(main).size(), 12);  // 换走之前保存了
        type("cd ../repo\r");
        QTRY_COMPARE(path(), main);
        QTRY_COMPARE(text().size(), 12);
    }

    void tools_data() {
        QTest::addColumn<int>("tool");
        QTest::addColumn<QString>("before");  // [ 和 ] 是选中的范围，只有 | 时是光标
        QTest::addColumn<QString>("after");
        const auto row = [](const char* name, int tool, const char* a, const char* b) { QTest::newRow(name) << tool << QString::fromUtf8(a) << QString::fromUtf8(b); };
        row("加粗", 0, "a {文字 }b", "a **{文字}** b");
        row("取消加粗", 0, "a **{文字}** b", "a {文字} b");
        row("取消加粗，选中了符号", 0, "a {**文字**} b", "a {文字} b");
        row("加粗，没有选中", 0, "a |", "a **|**");
        row("链接", 1, "看{这里}。", "看[这里](|)。");
        row("链接，选中网址", 1, "{https://a.b/c}", "[|](https://a.b/c)");
        row("链接，没有选中", 1, "|", "[|]()");
        row("标题", 2, "一\n二|三\n四", "一\n## 二|三\n四");
        row("取消标题", 2, "## 二|三", "二|三");
        row("列表改成标题", 2, "- 二|", "## 二|");
        row("列表", 3, "一\n{二\n\n三\n}四", "一\n{- 二\n\n- 三}\n四");
        row("取消列表", 3, "{- 二\n  - 三}", "{二\n  三}");
        row("任务改成列表", 3, "- [x] 二|", "- 二|");
        row("空行", 3, "|", "- |");
        row("任务", 4, "  - 二|\n三", "  - [ ] 二|\n三");
        row("取消任务", 4, "- [x] 二|", "二|");
        row("代码", 5, "用 {ls -l} 看", "用 `{ls -l}` 看");
        row("代码块", 5, "一\n{二\n三}\n四", "一\n```|\n二\n三\n```\n四");
    }
    void tools() {
        QFETCH(int, tool);
        QFETCH(QString, before);
        QFETCH(QString, after);
        open();
        edit();
        const int from = qMax(before.indexOf('{'), before.indexOf('|')), to = before.contains('{') ? before.indexOf('}') - 1 : from;
        const QString plain = QString(before).remove(QRegularExpression("[{}|]"));
        box()->setProperty("text", plain);
        QMetaObject::invokeMethod(box(), "select", Q_ARG(int, from), Q_ARG(int, to));
        if (from == to) box()->setProperty("cursorPosition", from);
        click("noteTool-" + QString::number(tool));
        QVERIFY(box()->hasActiveFocus());
        QString now = text();
        const int a = box()->property("selectionStart").toInt(), b = box()->property("selectionEnd").toInt();
        if (a == b) now.insert(box()->property("cursorPosition").toInt(), '|');
        else now.insert(b, '}').insert(a, '{');
        QCOMPARE(now, after);
        key(Qt::Key_Z, Qt::ControlModifier);  // 撤销只要一次
        QCOMPARE(text(), plain);
    }

    // 预览和编辑停在同一处；链接、查找
    void places() {
        open();
        QString long_;
        for (int i = 1; i <= 120; ++i) long_ += QString("段落 %1\n\n").arg(i);
        put(long_ + "[网址](https://example.com/a) 香蕉\n");
        QTRY_VERIFY_WITH_TIMEOUT(preview().contains("香蕉"), 10000);
        page("document.querySelector('[data-line=\"101\"]').scrollIntoView(); 1");  // 段落 51
        edit();
        const auto top = [&] { return text().left(box()->property("cursorPosition").toInt()).count('\n') + 1; };
        QVERIFY2(qAbs(top() - 101) <= 2, qPrintable(QString::number(top())));
        shot("note-long");
        const auto* flick = box()->parentItem()->parentItem();
        QVERIFY(flick->property("contentY").toDouble() > 500);
        key(Qt::Key_Escape);
        QTRY_VERIFY(shown("notePage"));
        const auto above = [&] { return page("document.querySelector('[data-line=\"101\"]').getBoundingClientRect().top").toDouble(); };
        QTRY_VERIFY2(qAbs(above()) < 60, qPrintable(QString::number(above())));
        key(Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(shown("webFind") && item("webFind")->hasActiveFocus());
        item("webFind")->setProperty("text", "香蕉");
        QTRY_COMPARE(textOf("webFindCount"), QString("1 / 1"));
        write("e");  // 写进输入框，不是切换到编辑
        QTRY_COMPARE(item("webFind")->property("text").toString(), QString("香蕉e"));
        QVERIFY(!shown("noteText"));
        key(Qt::Key_Escape);
        edit();
    }
};

CERDR_TEST_MAIN(NoteTest)
#include "note_test.moc"
