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
    // 可以选的一项上写的字
    QString wordsOn(const char* name) const {
        for (QQuickItem* i : item(name) ? item(name)->childItems() : QList<QQuickItem*>())
            if (const QString t = i->property("text").toString(); !t.isEmpty()) return t;
        return {};
    }
    // 卸载一项。要等上一件事做完，以及别的项移到新的位置
    void uninstall(const QString& row) {
        QTRY_VERIFY(in(row, "packageRemove") && in(row, "packageRemove")->isEnabled());
        QTest::qWait(100);
        clickIn(row, "packageRemove");
        QTRY_COMPARE(in(row, "packageRemove")->property("text").toString(), "确定卸载");
        QTest::qWait(50);
        clickIn(row, "packageRemove");
        QTRY_VERIFY(!item("package-" + row));
    }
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
    QString pack_ = "pack";  // 正在用的仓库
    QString repo() const { return dir_.path() + "/" + pack_; }
    void put(const QString& path, const QString& content) const { write("../" + pack_ + "/" + path, content); }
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

public:
    // 测试不联网：cerdr 提供的仓库换成本机的
    PackagesTest() {
        qputenv("GIT_CONFIG_COUNT", "1");
        qputenv("GIT_CONFIG_KEY_0", "url." + dir_.path().toUtf8() + "/official/.insteadOf");
        qputenv("GIT_CONFIG_VALUE_0", "https://github.com/liwei-cpp/");
    }

private slots:
    void init() {
        pack_ = "pack";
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

    // cerdr 提供的两个仓库，按一下就填好地址，列出其中的内容
    void ourRepositories() {
        for (const char* name : {"cerdr-mods", "cerdr-layouts"}) {
            pack_ = QString("official/") + name;
            QDir().mkpath(repo());
            git({"init", "-q"});
            if (pack_.endsWith("mods")) putMod("ours", "我们的");
            else put("layouts/clouds/layout.json", "{ \"title\": \"云上\" }");
            commit();
        }
        open();
        if (!shown("packagesAddress")) click("packagesAdd");
        QTRY_VERIFY(shown("packagesOurMods") && shown("packagesOurLayouts"));
        QTest::qWait(100);
        const auto address = [this] { return item("packagesAddress")->property("text").toString(); };
        click("packagesOurLayouts");
        QTRY_VERIFY2(in("layout/clouds", "packageAbout"), qPrintable(said()));
        QCOMPARE(address(), "https://github.com/liwei-cpp/cerdr-layouts");
        QTRY_VERIFY(item("packagesOurMods")->isEnabled());
        shot("packages-ours");
        click("packagesOurMods");
        QTRY_VERIFY2(in("mod/ours", "packageAbout"), qPrintable(said()));
        QCOMPARE(address(), "https://github.com/liwei-cpp/cerdr-mods");
        QVERIFY(!in("layout/clouds", "packageAbout") && !item("packages-install")->isEnabled());  // 只是查看
        press("Esc");
        QTRY_VERIFY(!shown("packages"));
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

    // 有版本标签的仓库：默认是稳定版，可以换成最新的；更新跟着安装时的选择走
    void released() {
        pack_ = "versions";
        QDir().mkpath(repo());
        git({"init", "-q", "-b", "trunk"});
        putMod("tagged", "有版本的");
        commit();
        open();
        lookAt(repo());
        QVERIFY(!shown("packagesStable") && !shown("packagesLatest"));  // 没有版本标签时不用选
        git({"tag", "v0.1.0"});
        const auto edit = [&](const char* title) {
            put("mods/tagged/Main.qml", QString("import Cerdr\nPanel { title: \"%1\" }\n").arg(title));
            commit();
        };
        edit("还没有做完");
        const auto content = [&] {
            QFile f(config() + "/mods/tagged/Main.qml");
            return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
        };
        const auto chosen = [&](const char* name) { return shown(name) && item(name)->property("selected").toBool(); };
        lookAt(repo());
        QTRY_VERIFY(chosen("packagesStable") && shown("packagesLatest") && !chosen("packagesLatest"));
        QCOMPARE(wordsOn("packagesStable"), "稳定版 v0.1.0");
        QCOMPARE(wordsOn("packagesLatest"), "最新（trunk）");
        QTest::qWait(50);
        shot("packages-stable");
        clickIn("mod/tagged", "packageCheck");
        click("packages-install");
        QTRY_VERIFY(said().contains("装好了 1 个") && api()->catalog()->mod("tagged"));
        QVERIFY(!content().contains("还没有做完"));
        QCOMPARE(about("mod/tagged"), "已经安装");

        // 换成最新的
        QTest::qWait(50);
        click("packagesLatest");
        QTRY_VERIFY(chosen("packagesLatest") && about("mod/tagged").contains("现在装的是稳定版"));
        QTest::qWait(50);
        shot("packages-switch");
        clickIn("mod/tagged", "packageCheck");
        click("packages-install");
        QTRY_VERIFY(content().contains("还没有做完") && said().contains("装好了 1 个"));
        QTRY_COMPARE(about("mod/tagged"), "已经安装");

        // 再换回稳定版，推送没有发布的内容不算更新
        QTest::qWait(50);
        click("packagesStable");
        QTRY_VERIFY(about("mod/tagged").contains("现在装的是最新的"));
        QTest::qWait(50);
        clickIn("mod/tagged", "packageCheck");
        click("packages-install");
        QTRY_VERIFY(!content().contains("还没有做完") && said().contains("装好了 1 个"));
        edit("发布了的");
        click("packagesInstalled");
        QTRY_VERIFY(about("mod/tagged").startsWith("v0.1.0（"));
        QTest::qWait(50);
        click("packages-check");
        QTRY_COMPARE(said(), "都是最新的。");
        git({"tag", "v0.2.0"});
        click("packages-check");
        QTRY_COMPARE(said(), "1 个有更新。");
        QCOMPARE(about("mod/tagged"), "有更新：v0.1.0 → v0.2.0");
        QTest::qWait(50);
        shot("packages-released");
        click("packages-install");
        QTRY_VERIFY(content().contains("发布了的") && about("mod/tagged").startsWith("v0.2.0（"));
        // 换一个仓库，又从稳定版开始
        click("packagesAdd");
        QTRY_VERIFY(shown("packagesLatest"));
        QTest::qWait(50);
        click("packagesLatest");
        QTRY_VERIFY(chosen("packagesLatest") && !said().startsWith("正在"));
        pack_ = "pack";
        lookAt(repo());
        QVERIFY(!shown("packagesLatest"));
        pack_ = "versions";
        lookAt(repo());
        QTRY_VERIFY(chosen("packagesStable"));
        click("packagesInstalled");
        QTRY_VERIFY(in("mod/tagged", "packageRemove"));
        uninstall("mod/tagged");
        click("packages-close");
        QTRY_VERIFY(!shown("packages"));
    }

    // 一个来源不在了，别的照常检查，原因写在从那里安装的各项下面
    void lostSource() {
        const QString good = repo();
        pack_ = "gone";
        QDir().mkpath(repo());
        git({"init", "-q"});
        putMod("orphan", "来源不在了的");
        putMod("orphan2", "另一个");
        commit();
        for (const QString& from : {repo(), good}) {
            open();
            lookAt(from);
            click("packagesAll");
            click("packages-install");
            QTRY_VERIFY(said().contains("装好了") || !shown("packages"));
            QTest::qWait(300);
            if (shown("missing")) press("Esc");
            QTRY_VERIFY(!shown("missing"));
        }
        QTRY_VERIFY(api()->catalog()->mod("orphan") && api()->catalog()->mod("first"));
        QVERIFY(QDir(repo()).removeRecursively());
        pack_ = "pack";
        open();
        click("packagesInstalled");
        QTRY_VERIFY(shown("packages-check"));
        QTest::qWait(50);
        click("packages-check");
        QTRY_COMPARE(said(), "其余的都是最新的，2 个没有检查成功。");
        QVERIFY2(about("mod/orphan").contains("不能取得") && about("mod/orphan").contains("/gone") && about("mod/orphan").endsWith("没有这个目录"), qPrintable(about("mod/orphan")));
        QVERIFY(about("mod/orphan2").contains("不能取得") && !about("mod/first").contains("不能取得"));
        QTest::qWait(50);
        shot("packages-lost");
        put("mods/first/Main.qml", "import Cerdr\nPanel { title: \"更新的\" }\n");
        commit();
        click("packages-check");
        QTRY_COMPARE(said(), "1 个有更新，2 个没有检查成功。");
        QVERIFY(ticked("mod/first") && item("packages-install")->isEnabled());
        // 卸载其中一个，另一个的原因还在
        uninstall("mod/orphan");
        QTRY_VERIFY(about("mod/orphan2").contains("不能取得"));
        for (const char* row : {"mod/orphan2", "mod/first", "mod/second", "layout/wide"}) uninstall(row);
        click("packages-close");
        QTRY_VERIFY(!shown("packages"));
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

    // 很多时可以滚动，只看一部分，全选和全不选。选中和安装都只管看得见的
    void many() {
        pack_ = "big";
        QDir().mkpath(repo());
        git({"init", "-q"});
        for (int i = 10; i < 50; ++i) putMod("many-" + QString::number(i), "第 " + QString::number(i) + " 个");
        putMod("many-new", "新接口的", ", \"cerdr\": \"1.99\"");
        for (const char* name : {"one", "two", "three"}) put(QString("layouts/") + name + "/layout.json", QString("{ \"title\": \"%1\" }").arg(name));
        commit();
        open();
        lookAt(repo());
        QQuickItem* const list = item("packagesList");
        const auto rows = [&] { return list->property("count").toInt(); };
        const auto button = [&] { return item("packages-install")->property("text").toString(); };
        const auto all = [&](const char* what) { return item("packagesAll")->property(what).toBool(); };
        QCOMPARE(rows(), 44);
        QVERIFY(shown("packagesAll") && shown("packagesMods") && !shown("packagesFresh"));  // 都没有安装，不用选
        // 列表在窗口里，滚轮能到最后
        const auto inside = [&](const char* name) { return QRectF(0, 0, win_->width(), win_->height()).contains(item(name)->mapRectToScene(item(name)->boundingRect())); };
        QVERIFY(inside("packages") && inside("packagesList"));
        QVERIFY(list->height() > 200 && list->property("contentHeight").toDouble() > list->height() * 2);
        shot("packages-many");
        const QPointF middle = list->mapToScene(list->boundingRect().center());
        for (int i = 0; i < 200 && !list->property("atYEnd").toBool(); ++i) {
            QWheelEvent wheel(middle, win_->mapToGlobal(middle), {}, {0, -360}, Qt::NoButton, {}, Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(win_, &wheel);
            QTest::qWait(20);
        }
        QTRY_VERIFY(list->property("atYEnd").toBool() && !list->property("moving").toBool());  // 还在滚动时，点击只是让它停下
        QVERIFY(in("layout/three", "packageAbout"));
        QTest::qWait(50);
        shot("packages-many-end");

        // 全选不包括不能装的；少选一个时是一部分
        click("packagesAll");
        QVERIFY(button().contains("43") && all("checked") && !all("partial"));
        clickIn("layout/three", "packageCheck");
        QVERIFY(button().contains("42") && all("partial"));
        QTest::qWait(50);
        shot("packages-partial");
        click("packagesAll");
        QVERIFY(button().contains("43") && !all("partial"));
        click("packagesAll");
        QVERIFY(button().contains("0") && !all("checked") && !item("packages-install")->isEnabled());

        // 只看 layout 时全选，不会选上 mod；看不见的不安装
        click("packagesLayouts");
        QTRY_COMPARE(rows(), 3);
        QTest::qWait(50);
        click("packagesAll");
        QVERIFY(button().contains("3") && all("checked"));
        click("packagesMods");
        QTRY_COMPARE(rows(), 41);
        QVERIFY(button().contains("0") && !all("checked"));
        QTest::qWait(50);
        clickIn("mod/many-10", "packageCheck");
        clickIn("mod/many-11", "packageCheck");
        QVERIFY(button().contains("2") && !button().contains("5"));
        click("packages-install");
        QTRY_VERIFY(api()->catalog()->mod("many-10") && api()->catalog()->mod("many-11"));
        QTRY_VERIFY(said().contains("装好了 2 个"));
        QVERIFY(!QFile::exists(config() + "/layouts/one"));

        // 装过一些以后，可以只看没有安装的
        QTRY_VERIFY(shown("packagesFresh"));
        click("packagesAny");
        QTRY_COMPARE(rows(), 44);
        QVERIFY(button().contains("3"));  // 刚才选的三个 layout 又看得见了
        QTest::qWait(50);
        click("packagesFresh");
        QTRY_COMPARE(rows(), 42);
        QVERIFY(!item("package-mod/many-10"));
        QTest::qWait(50);
        shot("packages-filter");
        press("Ctrl+A");
        QVERIFY(button().contains("41"));
        press("Ctrl+A");
        QVERIFY(button().contains("0"));
        // 已经安装的那一页也能只看一种
        click("packagesInstalled");
        QTRY_VERIFY(shown("package-mod/many-10"));
        QVERIFY(!shown("packagesFresh") && !shown("packagesAll"));
        QVERIFY(shown("packagesLayouts") == shown("package-layout/wide"));

        // 停在中间时卸载一个，仍然在原来的地方
        click("packagesAdd");
        QTRY_VERIFY(shown("packagesAll"));
        QTest::qWait(50);
        click("packagesAll");
        click("packages-install");
        QTRY_VERIFY_WITH_TIMEOUT(said().contains("装好了 41 个"), 20000);
        click("packagesInstalled");
        QTRY_VERIFY(rows() >= 42);
        QTest::qWait(100);
        list->setProperty("contentY", 800);
        QTest::qWait(100);
        QQuickItem* seen = nullptr;
        for (QQuickItem* i : items("packageRemove", list))
            if (const double y = i->mapToItem(list, {0, 0}).y(); i->isVisible() && y > 100 && y < 200) seen = i;
        QVERIFY(seen);
        const int before = rows();
        for (int i = 0; i < 2; ++i) {
            QTest::mouseClick(win_, Qt::LeftButton, {}, seen->mapToScene({20, 10}).toPoint());
            QTest::qWait(50);
        }
        QTRY_COMPARE(rows(), before - 1);
        QTRY_VERIFY(item("packages-check")->isEnabled());
        QVERIFY2(qAbs(list->property("contentY").toDouble() - 800) < 2, qPrintable(list->property("contentY").toString()));
        press("Esc");
        QTRY_VERIFY(!shown("packages"));
        for (const QString& one : QDir(config() + "/mods").entryList({"many-*"}, QDir::Dirs)) QVERIFY(QDir(config() + "/mods/" + one).removeRecursively());
        for (const char* one : {"one", "two", "three"}) QVERIFY(QDir(config() + "/layouts/" + one).removeRecursively());
        QTRY_VERIFY(!api()->catalog()->mod("many-20"));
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
