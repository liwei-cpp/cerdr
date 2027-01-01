// “安装和更新”：从 git 仓库安装 mod 和 layout，更新、换回上一版和卸载。
#include "window_test.h"

class PackagesTest : public WindowTest {
    Q_OBJECT
    CerdrApi* api() const { return CerdrApi::of(engine_.get()); }
    bool shown(const QString& name) const { return item(name) && item(name)->isVisible(); }
    bool terminal() const { return view_->hasActiveFocus(); }
    QString said() const { return textOf("packagesSaid"); }
    // 一行里的元素
    QQuickItem* in(const QString& row, const QString& name) const {
        QQuickItem* const r = item("package-" + row);
        const auto all = r ? items(name, r) : QList<QQuickItem*>();
        return all.isEmpty() ? nullptr : all[0];
    }
    QString about(const QString& row) const { return in(row, "packageAbout") ? in(row, "packageAbout")->property("text").toString() : ""; }
    bool ticked(const QString& row) const { return in(row, "packageCheck") && in(row, "packageCheck")->property("checked").toBool(); }
    void clickIn(const QString& row, const QString& name) {
        QQuickItem* const i = in(row, name);
        QVERIFY2(i && i->isVisible(), qPrintable(row + " " + name));
        QTest::mouseClick(win_, Qt::LeftButton, {}, i->mapToScene(i->boundingRect().center()).toPoint());
    }
    void git(const QStringList& args) const {
        QProcess git;
        git.setWorkingDirectory(repo());
        git.start("git", QStringList{"-c", "user.name=test", "-c", "user.email=test@example.com"} + args);
        if (!git.waitForFinished() || git.exitCode() != 0) qWarning() << git.readAllStandardError();
    }
    QString repo() const { return dir_.path() + "/pack"; }
    void put(const QString& path, const QString& content) const { write("../pack/" + path, content); }
    void commit() const {
        git({"add", "-A"});
        git({"commit", "-q", "-m", "一次提交"});
    }
    void putMod(const QString& id, const QString& title, const QString& more = {}) const {
        put("mods/" + id + "/mod.json", "{ \"id\": \"" + id + "\", \"title\": \"" + title + "\", \"main\": \"Main.qml\"" + more + " }");
        put("mods/" + id + "/Main.qml", "import Cerdr\nPanel {}\n");
    }
    void open() {
        if (!shown("packages")) api()->call("package.manage");
        QTRY_VERIFY(shown("packages"));
        QTRY_VERIFY(!terminal());
        QTest::qWait(100);
    }
    void lookAt(const QString& address) {
        if (!shown("packagesAddress")) click("packagesAdd");
        QTRY_VERIFY(shown("packagesAddress"));
        QTest::qWait(50);
        item("packagesAddress")->setProperty("text", address);
        click("packagesLook");
        QTRY_VERIFY(!said().isEmpty() && !said().startsWith("正在"));
        QTest::qWait(50);
    }

private slots:
    void init() {
        if (!QFile::exists(repo())) {
            QDir().mkpath(repo());
            git({"init", "-q"});
            putMod("first", "第一个", ", \"description\": \"做一件事\"");
            putMod("second", "第二个");
            putMod("later", "以后的", ", \"cerdr\": \"1.99\"");
            put("layouts/wide/layout.json", "{ \"title\": \"宽的\", \"toolbar\": [{ \"mod\": \"second\" }], \"mods\": { \"second\": \"" + repo() + "#mods/second\" } }");
            commit();
        }
        if (shown("packages")) click("packages-close");
        if (current().isEmpty()) workspaces_->create({{"folder", QDir::currentPath()}});
        QTRY_VERIFY(!current().isEmpty() && findView());
    }

    // 从设置打开。还没有安装时直接看仓库；只安装勾选的
    void installs() {
        api()->call("settings.show");
        QTRY_VERIFY(shown("managePackages"));
        QTest::qWait(100);
        click("managePackages");
        QTRY_VERIFY(shown("packages") && shown("packagesAddress") && !item("settings"));
        QTRY_VERIFY(item("packagesAddress")->hasActiveFocus());
        QVERIFY(item("packagesAddress")->property("text").toString().startsWith("https://github.com/"));
        QVERIFY(!item("packages-install")->isEnabled() && said().isEmpty());
        QTest::qWait(100);
        shot("packages-empty");

        lookAt(dir_.path() + "/nowhere");
        QVERIFY2(said().contains("不能取得"), qPrintable(said()));
        lookAt(repo());
        QVERIFY2(said().contains("3 个 mod、1 个 layout"), qPrintable(said()));
        for (const char* row : {"mod/first", "layout/wide"}) {  // 图标读到了，两种不同
            QQuickItem* const icon = in(row, "packageIcon");
            QVERIFY(icon && icon->isVisible() && icon->property("ready").toBool());
            QVERIFY(icon->property("source").toUrl().toString().startsWith(QString(row).section('/', 0, 0)));
        }
        for (const char* row : {"mod/first", "mod/second", "mod/later", "layout/wide"}) QVERIFY2(in(row, "packageAbout") && !ticked(row), row);
        QVERIFY(about("mod/later").contains("需要接口 1.99"));
        clickIn("mod/later", "packageCheck");
        QVERIFY(!ticked("mod/later") && !item("packages-install")->isEnabled());
        clickIn("mod/first", "packageAbout");  // 点一行的任何地方
        QVERIFY(ticked("mod/first") && item("packages-install")->isEnabled());
        clickIn("mod/second", "packageCheck");
        clickIn("mod/second", "packageCheck");
        QVERIFY(!ticked("mod/second"));
        shot("packages-repository");
        click("packages-install");
        QTRY_VERIFY(api()->catalog()->mod("first"));
        QTRY_VERIFY(said().contains("装好了 1 个"));
        QCOMPARE(about("mod/first"), "已经安装");
        QVERIFY(!ticked("mod/first") && !in("mod/first", "packageCheck")->isEnabled());
        QVERIFY(!QFile::exists(config() + "/mods/second") && !api()->catalog()->mod("second"));
        press("Esc");
        QTRY_VERIFY(!shown("packages") && terminal());
        QCOMPARE(problem(), QString());
    }

    // 刚装好的 layout 缺少 mod 时接着询问
    void asksForMissing() {
        open();
        QVERIFY(!shown("packagesAddress") && in("mod/first", "packageRemove"));  // 已经有安装的，先看它们
        lookAt(repo());
        clickIn("layout/wide", "packageCheck");
        click("packages-install");
        QTRY_VERIFY(shown("missing") && !shown("packages"));
        QVERIFY(textOf("missingTitle").contains("宽的"));
        QTRY_VERIFY(win_->activeFocusItem() && win_->activeFocusItem()->isAncestorOf(item("missing")));
        QTest::qWait(50);
        press("Esc");
        QTRY_VERIFY(!shown("missing") && terminal());
        QCOMPARE(api()->layout()["id"].toString(), "main");  // 不自动换用
    }

    // 检查更新，换回上一版，再换回来，卸载
    void updates() {
        const QString main = config() + "/mods/first/Main.qml";
        const auto content = [&] {
            QFile f(main);
            return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
        };
        open();
        QVERIFY(!shown("packages-install") && !in("mod/first", "packageSwap")->isVisible());
        click("packages-check");
        QTRY_COMPARE(said(), "都是最新的。");
        put("mods/first/Main.qml", "import Cerdr\nPanel { title: \"新的\" }\n");
        commit();
        click("packages-check");
        QTRY_VERIFY(said().contains("1 个有更新"));
        QVERIFY(ticked("mod/first") && about("mod/first").contains("有更新") && !in("layout/wide", "packageCheck")->isVisible());
        QTest::qWait(50);
        shot("packages-updates");
        click("packages-install");
        QTRY_VERIFY(content().contains("新的") && said().contains("装好了 1 个"));
        QTRY_VERIFY(in("mod/first", "packageSwap") && in("mod/first", "packageSwap")->isVisible());
        QVERIFY(!shown("packages-install"));
        QTest::qWait(50);
        clickIn("mod/first", "packageSwap");
        QTRY_VERIFY(!content().contains("新的") && item("packages-check")->isEnabled());
        QTest::qWait(50);
        clickIn("mod/first", "packageSwap");
        QTRY_VERIFY(content().contains("新的") && item("packages-check")->isEnabled());

        clickIn("mod/first", "packageRemove");
        QTRY_COMPARE(in("mod/first", "packageRemove")->property("text").toString(), "确定卸载");
        QTest::qWait(50);
        QVERIFY(QFile::exists(main));
        shot("packages-remove");
        clickIn("mod/first", "packageRemove");
        QTRY_VERIFY(!item("package-mod/first") && !api()->catalog()->mod("first"));
        QVERIFY(!QFile::exists(config() + "/mods/first") && !QFile::exists(config() + "/mods/.old-first"));
        click("packages-close");
        QTRY_VERIFY(!shown("packages") && terminal());
    }

    // 只用键盘。自己放进来的列出来，但是不能卸载
    void keyboard() {
        installMod("own", "\"description\": \"自己的\"", "Panel {}");
        QTRY_VERIFY(api()->catalog()->mod("own"));
        open();
        QTRY_VERIFY(about("mod/own").contains("自己放进来的"));
        QVERIFY(!in("mod/own", "packageRemove")->isVisible() && !in("mod/own", "packageCheck")->isVisible());
        press("Tab");
        QTRY_VERIFY(shown("packagesAddress") && item("packagesAddress")->hasActiveFocus());
        item("packagesAddress")->setProperty("text", repo());
        press("Return");
        QTRY_VERIFY(said().contains("1 个 layout"));
        const auto selected = [&](const QString& row) { return item("package-" + row)->property("selected").toBool(); };
        press("Down");
        QTRY_VERIFY(selected("mod/first"));  // mod 在前面
        for (int i = 0; i < 5; ++i) press("Down");
        QTRY_VERIFY(selected("layout/wide"));
        for (int i = 0; i < 3; ++i) press("Up");
        QTRY_VERIFY(selected("mod/first") && !item("packagesAddress")->hasActiveFocus());
        press("Space");
        QVERIFY(ticked("mod/first"));
        press("Up");
        QTRY_VERIFY(item("packagesAddress")->hasActiveFocus());
        press("Down");
        press("Return");
        QTRY_VERIFY(api()->catalog()->mod("first") && said().contains("装好了 1 个"));
        press("Ctrl+Shift+P");  // 对话框开着时，快捷键不起作用
        QTest::qWait(100);
        QVERIFY(!item("modMenu") && shown("packages"));
        press("Esc");
        QTRY_VERIFY(!shown("packages") && terminal());
    }

    // 安装时关上，做完以后在底部说明
    void inBackground() {
        open();
        lookAt(repo());
        clickIn("mod/second", "packageCheck");
        click("packages-install");
        press("Esc");
        QTRY_VERIFY(!shown("packages"));
        QTRY_VERIFY(api()->catalog()->mod("second"));
        QTRY_COMPARE(problem(), "已经安装 second");
        click("notice");
    }
};

CERDR_TEST_MAIN(PackagesTest)
#include "packages_test.moc"
