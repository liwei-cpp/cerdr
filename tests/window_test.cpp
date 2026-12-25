// 用真正的 server 和窗口界面测试：按键、输入法、画面、关闭窗口后继续运行、多个 agent、mod。
// 设置 CERDR_SHOTS=<目录> 时保存截图。
#include <QClipboard>
#include <QJsonArray>
#include <QJsonDocument>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QDesktopServices>
#include <QInputMethodEvent>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QPointer>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>

#include "links.h"
#include "terminal_view.h"

class WindowTest : public QObject {
    Q_OBJECT
    QTemporaryDir dir_;
    std::unique_ptr<QQmlApplicationEngine> engine_;
    QQuickWindow* win_ = nullptr;
    QUrl opened_;  // 最近一次交给浏览器的网址
    QPointer<TerminalView> view_;  // 当前显示的终端，关闭后自动变为空
    Workspaces* workspaces_ = nullptr;

    static constexpr auto kCtrlShift = Qt::ControlModifier | Qt::ShiftModifier;

    // 工作区用编号表示
    static QString idOf(const WorkspaceInfo* w) { return w ? w->id() : QString(); }
    static QStringList idsOf(const QList<WorkspaceInfo*>& list) {
        QStringList out;
        for (const WorkspaceInfo* w : list) out << w->id();
        return out;
    }
    QString current() const { return idOf(workspaces_->current()); }
    QStringList order() const { return idsOf(workspaces_->order()); }
    QStringList waiting() const { return idsOf(workspaces_->waiting()); }
    WorkspaceInfo* workspace(const QString& id) const {
        for (WorkspaceInfo* w : workspaces_->order())
            if (w->id() == id) return w;
        return nullptr;
    }
    // 工作区中的终端
    TerminalInfo* info(const QString& id) const {
        static TerminalInfo none("", nullptr);
        const WorkspaceInfo* w = workspace(id);
        return w && w->terminal() ? w->terminal() : &none;
    }
    QString closing() const {
        return idOf(qobject_cast<WorkspaceInfo*>(win_->property("asking").value<QObject*>()));
    }
    QString closingPanel() const {
        const auto* p = qobject_cast<PanelInfo*>(win_->property("asking").value<QObject*>());
        return p ? p->id() : QString();
    }
    void setClosing(WorkspaceInfo* w) { win_->setProperty("asking", QVariant::fromValue<QObject*>(w)); }
    QString problem() const { return win_->property("problem").toString(); }
    // Repeater 创建的元素没有 QObject 上的父子关系，因此沿画面的层次查找
    QList<QQuickItem*> items(const QString& name, QQuickItem* from = nullptr) const {
        QList<QQuickItem*> found;
        for (QQuickItem* i : (from ? from : win_->contentItem())->childItems()) {
            if (i->objectName() == name) found << i;
            found << items(name, i);
        }
        return found;
    }
    QQuickItem* item(const QString& name) const { return items(name).value(0); }
    bool findView() {
        view_ = nullptr;
        for (QQuickItem* i : items("terminal"))
            if (auto* v = qobject_cast<TerminalView*>(i); v->isVisible() && v->term() == info(current())->address()) view_ = v;
        return view_ && view_->hasActiveFocus();
    }
    // 运行一条命令，模拟 agent
    void run(const QString& command) {
        const QString before = current();
        workspaces_->create({{"command", command}, {"folder", "/"}});
        QTRY_VERIFY(current() != before && findView());
    }
    static QString report(const char* fields) {
        return QStringLiteral("printf '\\033]7501;%1\\007'; ").arg(fields);
    }

    // 新出现的元素到绘制时才排好位置，因此先绘制一次
    QPoint middle(const QString& name) {
        win_->grabWindow();
        QQuickItem* i = item(name);
        return i ? i->mapToScene({i->width() / 2, i->height() / 2}).toPoint() : QPoint(-1, -1);
    }
    void click(const QString& name) { QTest::mouseClick(win_, Qt::LeftButton, {}, middle(name)); }
    static QList<QQuickItem*> allItems(QQuickItem* from) {
        QList<QQuickItem*> all{from};
        for (qsizetype i = 0; i < all.size(); ++i) all += all[i]->childItems();
        return all;
    }
    // 打开后显示的工作区里没有终端
    void openWindowAt(const QString& id) {
        engine_ = std::make_unique<QQmlApplicationEngine>();
        engine_->loadFromModule("Cerdr.Shell", "Main");
        win_ = qobject_cast<QQuickWindow*>(engine_->rootObjects().value(0));
        QVERIFY(win_);
        workspaces_ = CerdrApi::of(engine_.get())->workspaces();
        win_->requestActivate();
        QTRY_COMPARE(current(), id);
    }
    void openWindow(bool safe = false) {
        engine_ = std::make_unique<QQmlApplicationEngine>();
        engine_->setInitialProperties({{"safe", safe}, {"folder", QDir::currentPath()}});
        engine_->loadFromModule("Cerdr.Shell", "Main");
        QVERIFY(!engine_->rootObjects().isEmpty());
        win_ = qobject_cast<QQuickWindow*>(engine_->rootObjects().first());
        workspaces_ = CerdrApi::of(engine_.get())->workspaces();
        win_->requestActivate();
        QTRY_VERIFY(item("newWorkspace") || findView());
        if (current().isEmpty()) {
            shot("new");
            QTest::keyClick(win_, Qt::Key_T, kCtrlShift);
        }
        QTRY_VERIFY(findView());
    }
    void type(const QString& s) {
        for (const QChar c : s) {
            if (c.unicode() < 0x80) {
                QTest::keyClick(win_, c.toLatin1());
                continue;
            }
            QInputMethodEvent commit("", {});  // 中文由输入法提交，不是按键
            commit.setCommitString(c);
            QCoreApplication::sendEvent(view_, &commit);
        }
        QTest::keyClick(win_, Qt::Key_Return);
    }
    void shot(const char* name) {
        const QString d = qEnvironmentVariable("CERDR_SHOTS");
        if (!d.isEmpty()) win_->grabWindow().save(d + "/" + name + ".png");
    }
    static bool onBattery() {
        QDirIterator supplies("/sys/class/power_supply", QDir::Dirs | QDir::NoDotAndDotDot);
        const auto read = [](const QString& path) {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? f.readAll().trimmed() : QByteArray();
        };
        while (supplies.hasNext()) {  // USB 接口也会列在这里，只看电池
            const QString d = supplies.next();
            if (read(d + "/type") == "Battery" && read(d + "/status") == "Discharging") return true;
        }
        return false;
    }
    // 列表中各组的标题，从上到下
    QStringList headings() const {
        QList<QQuickItem*> found = items("group");
        std::ranges::sort(found, {}, [](const QQuickItem* i) { return i->y(); });
        QStringList out;
        for (const QQuickItem* i : found) out << i->property("text").toString();
        return out;
    }
    QString config() const { return dir_.path() + "/config"; }
    void write(const QString& path, const QString& content) const {
        const QString full = config() + '/' + path;
        QDir().mkpath(QFileInfo(full).path());
        QFile f(full);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(content.toUtf8());
    }
    void installMod(const QString& id, const QString& fields, const QString& qml) const {
        write("mods/" + id + "/Main.qml", "import QtQuick\nimport Cerdr\n" + qml);
        write("mods/" + id + "/mod.json",
              QStringLiteral("{\"id\": \"%1\", \"title\": \"%1\", \"main\": \"Main.qml\", %2}").arg(id, fields));
    }
    // 在当前工作区中打开面板。3.3 之后改为点击工具栏
    void openPanel(const QJsonObject& what) {
        QJsonObject p = what;
        p["workspace"] = current();
        QString error = "没有应答";
        CerdrApi::of(engine_.get())->link()->request("panel.open", p, [&](const QJsonObject&, const QString& e) { error = e; });
        QTRY_COMPARE(error, QString());
    }
    QString textOf(const char* name) const {
        const QQuickItem* i = item(name);
        return i && i->isVisible() ? i->property("text").toString() : QString();
    }
    // 失败时说明窗口和后台程序各自的情况
    QString state() const {
        const auto run = [](const QStringList& args) {
            QProcess p;
            p.start(QCoreApplication::applicationDirPath() + "/cerdr", args);
            p.waitForFinished(3000);
            return QString::fromUtf8(p.readAllStandardOutput() + p.readAllStandardError()).trimmed();
        };
        if (!view_) return "没有终端\nls: " + run({"ls"});
        ServerLink* l = view_->link();
        return QStringLiteral("term=%1 grid=%2x%3 ready=%4 error=%5 problem=%6\nls: %7\nread: %8")
            .arg(view_->term()).arg(view_->columns()).arg(view_->rows()).arg(l && l->ready())
            .arg(l ? l->error() : "", problem(), run({"ls"}),
                 run({"read", view_->term()}));
    }
    bool shows(const QString& s) const { return view_ && view_->plainText().contains(s); }

public slots:
    void openedUrl(const QUrl& url) { opened_ = url; }

private slots:
    void initTestCase() {
        qputenv("CERDR_DIR", dir_.path().toUtf8() + "/run");
        qputenv("CERDR_CONFIG_DIR", config().toUtf8());
        qputenv("CERDR_STATE_DIR", dir_.path().toUtf8() + "/state");
        qputenv("CLAUDE_CONFIG_DIR", dir_.path().toUtf8() + "/claude");  // 不能碰用户真正的设置
        if (const QString font = qEnvironmentVariable("CERDR_TEST_FONT"); !font.isEmpty())
            write("settings.json", "{\"fontFamily\": \"" + font + "\"}");
        qputenv("SHELL", "/bin/sh");
        qputenv("PS1", "$ ");
        qputenv("ENV", "");
        qputenv("LC_ALL", "C.UTF-8");
        openWindow();
        if (QTest::currentTestFailed()) return;
        QTRY_VERIFY2(shows("$"), qPrintable(state()));
    }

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
        shot("glyphs");
        const QImage image = win_->grabWindow();
        const qreal scale = image.devicePixelRatio();
        // 一格中的墨迹：各个像素与背景的差别之和
        const auto ink = [&](int x, int y, int cells = 1) {
            const QRectF r = view_->mapRectToScene(QRectF(view_->cellRect(x, y)));
            const qreal width = r.width() * cells;
            const QColor back = image.pixelColor(((r.topLeft() + QPointF(1, 1)) * scale).toPoint());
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

    void speed() {
        // 最不利的情况：整屏都是中文，每行都变化
        type("i=0; while [ $i -lt 200 ]; do echo \"$i 正在检查这个项目里的全部文件，请稍等片刻 reading src/main.cpp 第 $i 行\"; i=$((i+1)); done");
        QTRY_VERIFY(shows("第 199 行"));
        QTest::qWait(100);
        double worst = 0, sum = 0;
        int n = 0, rows = 0;
        for (int i = 0; i < 40; ++i) {
            const QPointF at = view_->mapToScene({100, 100});
            const int before = view_->paintCount();
            QWheelEvent e(at, at, {}, {0, i % 20 < 10 ? 120 : -120}, {}, {},
                          Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(win_, &e);
            QTest::qWait(16);
            // 没有重新绘制时，留下的是之前的数字，不能重复计算
            if (view_->paintCount() == before || view_->lastPaintRows() < view_->rows() / 2) continue;
            worst = std::max(worst, view_->lastPaintMs());
            sum += view_->lastPaintMs();
            rows = view_->lastPaintRows();
            ++n;
        }
        shot("chinese");
        qInfo("整屏中文滚动：%d 行，平均 %.2f 毫秒，最慢 %.2f 毫秒（%d 次）", rows, sum / std::max(1, n), worst, n);
        if (onBattery()) QSKIP("正在使用电池，处理器会降低速度，只记录结果，不判断是否合格");
        QVERIFY(n > 20);
        QVERIFY2(sum / n < 16.7, "平均每帧超过一次屏幕刷新的时间");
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
            return win_->grabWindow().pixelColor(p.toPoint());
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

    void agents() {
        const QString shell = current();
        run(report("state=working:app=demo") + "echo agent-A; read x; " +
            report("state=blocked:kind=permission:app=demo:msg=cm0gLXJmIGJ1aWxk") + "read x");
        const QString a = current();
        run(report("state=working:app=demo") + "echo agent-B; read x; " + report("state=done:app=demo") + "read x");
        const QString b = current();
        QCOMPARE(order(), QStringList({shell, a, b}));
        QTRY_COMPARE(info(a)->state(), "working");

        // 两个 agent 在后台变化，用户正在看 shell
        const auto poke = [&](const QString& id) {
            view_->link()->send({{"t", "term.text"}, {"term", info(id)->address()}, {"text", "\n"}});
        };
        QTest::mouseClick(win_, Qt::LeftButton, {}, item("row-" + shell)->mapToScene({60, 15}).toPoint());
        QTRY_VERIFY(current() == shell && findView());
        poke(b);
        QTRY_COMPARE(waiting(), QStringList{b});
        poke(a);
        QTRY_COMPARE(waiting(), QStringList({a, b}));  // 等待许可比已完成更紧急
        QCOMPARE(order(), QStringList({a, b, shell}));
        QCOMPARE(info(a)->message(), "rm -rf build");
        QCOMPARE(current(), shell);  // 不打断用户
        // 两个等待处理的在最上面，其余的在自己项目的标题下面
        QTRY_COMPARE(headings(), QStringList({"等你处理", "cerdr"}));
        QTRY_VERIFY(item("row-" + a)->y() < item("row-" + b)->y() && item("row-" + b)->y() < item("row-" + shell)->y());
        QTest::qWait(200);  // 等移动的动画结束
        shot("agents");

        QTest::keyClick(win_, Qt::Key_J, kCtrlShift);
        QTRY_VERIFY(current() == a && findView());
        QTRY_VERIFY(shows("agent-A"));
        shot("waiting");
        QTest::keyClick(win_, Qt::Key_J, kCtrlShift);
        QTRY_VERIFY(current() == b && findView());
        QTRY_VERIFY(shows("agent-B"));
        QTRY_COMPARE(waiting(), QStringList{a});  // 看过之后不再提醒
        QTest::keyClick(win_, Qt::Key_Down, kCtrlShift);
        QTRY_VERIFY(current() != b && findView());

        // 关闭正在等待的 agent 要先确认
        workspaces_->select(workspace(a));
        QTRY_VERIFY(findView());
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QCOMPARE(closing(), a);
        QTest::qWait(50);
        shot("closing");
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(findView());
        QVERIFY(order().contains(a));
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(!order().contains(a));
        QTRY_VERIFY(findView());

        workspaces_->select(workspace(b));
        QTRY_VERIFY(findView());
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTRY_COMPARE(order(), QStringList{shell});
        QTRY_VERIFY(findView());
    }

    void renameAndCreate() {
        const QString shell = current();
        QTest::mouseDClick(win_, Qt::LeftButton, {}, item("row-" + shell)->mapToScene({60, 15}).toPoint());
        QTRY_VERIFY(!view_->hasActiveFocus());
        type("main-shell");
        QTRY_COMPARE(workspace(shell)->name(), "main-shell");
        QTRY_VERIFY(findView());

        // 不需要指定目录：在当前终端所在的目录中新建，直接按数字选择程序
        QTRY_VERIFY(shows("$"));
        type("cd /usr/share");
        QTRY_COMPARE(info(shell)->cwd(), "/usr/share");
        QTest::keyClick(win_, Qt::Key_N, kCtrlShift);
        QTRY_VERIFY(item("newWorkspace"));
        QTRY_VERIFY(!view_->hasActiveFocus());
        QCOMPARE(textOf("place"), "在 /usr/share");
        QTest::qWait(50);
        shot("create");
        QTest::keyClick(win_, Qt::Key_1);
        QTRY_VERIFY(!item("newWorkspace") && current() != shell && findView());
        QTRY_COMPARE(info(current())->cwd(), "/usr/share");
        QTRY_VERIFY(shows("$"));
        type("exit");
        QTRY_VERIFY(current() == shell && findView());

        // 修改目录：有错误时说明原因，改正后可以继续；Esc 先回到菜单，再关闭
        QTest::keyClick(win_, Qt::Key_N, kCtrlShift);
        QTRY_VERIFY(item("newWorkspace") && !view_->hasActiveFocus());
        QTest::keyClick(win_, Qt::Key_Up);  // 最后两项是“更多…”和终端
        QTest::keyClick(win_, Qt::Key_Up);
        QTest::keyClick(win_, Qt::Key_Tab);
        QTRY_VERIFY(item("folder")->hasActiveFocus());
        QCOMPARE(item("folder")->property("text").toString(), "/usr/share");
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("folder")->isVisible() && !item("folder")->hasActiveFocus());
        QTest::keyClick(win_, Qt::Key_Tab);
        QTRY_VERIFY(item("folder")->hasActiveFocus());
        item("folder")->setProperty("text", "/no/such/dir");
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(item("newWorkspace")->property("problem").toString().contains("/no/such/dir"));
        QTest::qWait(50);
        shot("create-folder");
        item("folder")->setProperty("text", "/usr");
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(!item("newWorkspace") && current() != shell && findView());
        QTRY_COMPARE(info(current())->cwd(), "/usr");
        QTRY_VERIFY(shows("$"));
        type("exit");
        QTRY_VERIFY(current() == shell && findView());
        QTest::keyClick(win_, Qt::Key_N, kCtrlShift);
        QTRY_VERIFY(item("newWorkspace") && !view_->hasActiveFocus());
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("newWorkspace") && findView());
    }

    // 同一项目的终端排在一起，跟随终端当前所在的目录
    void projects() {
        const QString shell = current(), base = QFileInfo(dir_.path()).canonicalFilePath() + "/code";
        for (const char* repo : {"/web/app", "/old/app"}) {
            QVERIFY(QDir().mkpath(base + repo + "/.git") && QDir().mkpath(base + repo + "/src"));
            QFile head(base + repo + "/.git/HEAD");
            QVERIFY(head.open(QIODevice::WriteOnly));
            head.write("ref: refs/heads/main\n");
        }
        const auto open = [&](const QString& folder) {
            const QString before = current();
            workspaces_->create({{"folder", folder}});
            QTRY_VERIFY(current() != before && findView());
            QTRY_VERIFY(shows("$"));
        };
        type("cd /");
        QTRY_COMPARE(headings(), QStringList{"/"});
        open(base + "/web/app");
        const QString app = current();
        QTRY_COMPARE(headings(), QStringList({"/", "app"}));
        open("/");
        const QString moved = current();
        QTRY_COMPARE(order(), QStringList({shell, moved, app}));
        QTRY_VERIFY(item("row-" + moved)->y() < item("row-" + app)->y());

        // 进入项目的子目录后，移到那个项目的组
        type("cd " + base + "/web/app/src");
        QTRY_COMPARE(order(), QStringList({shell, app, moved}));
        QTRY_COMPARE(workspace(moved)->project(), base + "/web/app");  // 由工作线程读取，稍后才有
        QTRY_COMPARE(headings(), QStringList({"/", "app"}));
        QTest::keyClick(win_, Qt::Key_Up, kCtrlShift);  // 切换的顺序与看到的一致
        QTRY_VERIFY(current() == app && findView());

        open(base + "/old/app");  // 名字相同的两个项目，加上所在的目录来区分
        const QString old = current();
        QTRY_COMPARE(headings(), QStringList({"/", "web/app", "old/app"}));
        QTest::qWait(150);
        shot("projects");
        for (const QString& id : {old, moved, app}) {
            workspaces_->select(workspace(id));
            QTRY_VERIFY(findView());
            type("exit");
            QTRY_VERIFY(!order().contains(id));
        }
        QTRY_VERIFY(current() == shell && findView());
        QCOMPARE(headings(), QStringList{"/"});
    }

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
        QTest::keyClick(win_, Qt::Key_Return);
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
        QCOMPARE(items("panelBar").size(), 1);  // 终端没有
        QVERIFY(!item("use-review") || !item("use-review")->isVisible());
        QVERIFY(!item("pin")->isVisible() && item("maximize")->isVisible());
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
        click("closePanel");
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
        QVERIFY(item("button-side-by-side") && item("button-side-by-side")->property("open").toBool());
        QVERIFY(!item("button-review"));
        // 从菜单中打开能做同一件事的另一个，是换成它，不是再打开一个。菜单自己没有标题栏
        QTest::keyClick(win_, Qt::Key_P, kCtrlShift);
        QTRY_VERIFY(item("mod-review"));
        QCOMPARE(items("panelBar").size(), 1);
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
        QTRY_VERIFY(!closingPanel().isEmpty());
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(item("review") && !item("sideBySide"));
        QCOMPARE(workspace(agent)->panels()->count(), 2);
        QCOMPARE(workspace(agent)->asks(), "审阅代码改动");
        QTRY_VERIFY(item("button-review") && item("button-review")->property("open").toBool() && !item("button-side-by-side"));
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
        QTest::keyClick(win_, Qt::Key_Return);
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
        click("maximize");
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
        // 终端没有标题栏，用快捷键放大
        QTRY_COMPARE(view_ && workspace(agent)->panels()->count() == 3, true);
        click("closePanel");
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
        QCOMPARE(textOf("myTitle"), item("review")->property("title").toString());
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

    // 同一个工作区里的两个终端，输入只进入有焦点的那个
    void twoTerminals() {
        openPanel({{"function", "terminal.open"}});
        QTRY_COMPARE(workspaces_->current()->terminals().size(), 2);
        QList<TerminalView*> views;
        for (QQuickItem* i : items("terminal"))
            if (auto* v = qobject_cast<TerminalView*>(i); v->isVisible()) views << v;
        QCOMPARE(views.size(), 2);
        QTRY_VERIFY(views[0]->plainText().contains("$") && views[1]->plainText().contains("$"));
        for (TerminalView* v : views) {
            QTest::mouseClick(win_, Qt::LeftButton, {}, v->mapToScene({50, 200}).toPoint());
            QTRY_VERIFY(v->hasActiveFocus());
            view_ = v;
            type("echo only-" + v->term().section('/', -1) + " 中文");
            QTRY_VERIFY(shows("\nonly-" + v->term().section('/', -1) + " 中文"));
        }
        QVERIFY(!views[0]->plainText().contains("only-" + views[1]->term().section('/', -1) + ' '));
        QVERIFY(!views[1]->plainText().contains("only-" + views[0]->term().section('/', -1) + ' '));
        shot("two-terminals");
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);  // 只关闭有焦点的面板
        QTRY_COMPARE(workspaces_->current()->terminals().size(), 1);
        QTRY_VERIFY(findView());
    }

    void panelSpeed() {
        installMod("quick", "\"placement\": \"bottom\"", "Panel { Text { objectName: \"quick\"; text: \"ok\" } }\n");
        QTRY_VERIFY(CerdrApi::of(engine_.get())->catalog()->mod("quick"));
        double worst = 0;
        QStringList times;
        for (int i = 0; i < 5; ++i) {
            QElapsedTimer t;
            t.start();
            CerdrApi::of(engine_.get())->link()->request("panel.open", {{"mod", "quick"}, {"workspace", current()}}, nullptr);
            while (!item("quick") && t.elapsed() < 2000) QCoreApplication::processEvents();
            times << QString::number(double(t.nsecsElapsed()) / 1e6, 'f', 1);
            worst = std::max(worst, double(t.nsecsElapsed()) / 1e6);
            QVERIFY(item("quick"));
            QMetaObject::invokeMethod(item("quick")->parentItem(), "close");
            QTRY_VERIFY(!item("quick"));
        }
        qInfo("打开一个面板，从请求到出现：%s 毫秒", qPrintable(times.join("、")));
        QVERIFY(worst < 50);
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
            old.nextPendingConnection()->write("{\"t\":\"hello\",\"protocol\":1,\"caps\":[\"term\",\"status\",\"workspace\"]}\n");
        });
        engine_ = std::make_unique<QQmlApplicationEngine>();
        engine_->loadFromModule("Cerdr.Shell", "Main");
        win_ = qobject_cast<QQuickWindow*>(engine_->rootObjects().value(0));
        QVERIFY(win_);
        win_->requestActivate();
        const ServerLink* link = CerdrApi::of(engine_.get())->link();
        QTRY_VERIFY(link->error().contains("旧版本"));
        shot("old-server");
        qputenv("CERDR_DIR", real);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(link->ready() && link->error().isEmpty());
        workspaces_ = CerdrApi::of(engine_.get())->workspaces();
        QTRY_VERIFY(findView());
    }

    void links() {
        const auto at = [](const QString& text, const QString& part) {
            const Link l = findLink(text, text.indexOf(part) + 1, "/work");
            return l.url + l.path + (l.line ? ":" + QString::number(l.line) : QString());
        };
        QCOMPARE(at("见 https://a.cn/x_(y)?q=1。然后", "a.cn"), "https://a.cn/x_(y)?q=1");
        QCOMPARE(at("(https://a.cn/x).", "a.cn"), "https://a.cn/x");
        QCOMPARE(at("修改了 src/main.cpp:42:7: 错误", "main"), "/work/src/main.cpp:42");
        QCOMPARE(at("打开“docs/说明.pdf”，", "说明"), "/work/docs/说明.pdf");
        QCOMPARE(at("⏺ Update(src/../a.h)", "a.h"), "/work/a.h");
        QCOMPARE(at("file:///tmp/a%20b.pdf", "tmp"), "/tmp/a b.pdf");
        QCOMPARE(at("~/notes.md.", "notes"), QDir::homePath() + "/notes.md");
        for (const char* plain : {"hello world", "3.14", "a / b"}) QCOMPARE(at(plain, "").isEmpty(), true);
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
        for (QQuickItem* i : items("pdfReader"))  // 整页都在面板之内
            if (i->isVisible())
                for (QQuickItem* c : allItems(i))
                    if (c->inherits("QQuickPdfPageImage") || c->inherits("QQuickImage"))
                        if (c->height() > 200)
                            QVERIFY(i->boundingRect().toAlignedRect().contains(QPoint(int(c->mapToItem(i, QPointF()).x()), 1)) &&
                                    c->mapToItem(i, QPointF(c->width(), 0)).x() <= i->width());
        shot("pdf-beside");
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
            win_->grabWindow();
            for (QQuickItem* i : items("line"))
                if (i->isVisible() && i->property("row").toMap()["text"].toString().contains(text)) return i;
            return static_cast<QQuickItem*>(nullptr);
        };
        const auto clickItem = [&](QQuickItem* i) {
            QVERIFY(i);
            QMetaObject::invokeMethod(item("changes"), "positionViewAtIndex", i->parentItem()->property("index").toInt(), 1);
            win_->grabWindow();
            QTest::mouseClick(win_, Qt::LeftButton, {}, i->mapToScene({i->width() / 2, i->height() / 2}).toPoint());
        };
        const auto write = [&](const QString& text) {  // 在有焦点的输入框中写
            QInputMethodEvent commit("", {});
            commit.setCommitString(text);
            QCoreApplication::sendEvent(win_->activeFocusItem(), &commit);
        };

        // 用户正在另一个工作区里工作，不受打扰
        run("cd '" + repo + "'; " + report("state=working") + "read x; cerdr call diff.view --repo . --wait > ../out.txt; echo $? > ../code.txt; " +
            report("state=idle") + "read y; cerdr call diff.view --repo . --wait > ../again.txt; cat");
        const QString agent = current();
        QTRY_COMPARE(info(agent)->state(), "working");
        QTRY_COMPARE(info(agent)->cwd(), repo);
        workspaces_->select(workspace(shell));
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

        // 在一行上写意见。Esc 放弃，Ctrl+回车确定，点击可以修改
        clickItem(lines("compute(40)"));
        QTRY_VERIFY(win_->activeFocusItem() && win_->activeFocusItem()->objectName() == "commentEdit");
        write("不要");
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("commentEdit"));
        QCOMPARE(items("note").size(), 0);
        clickItem(lines("compute(40)"));
        QTRY_VERIFY(item("commentEdit") && item("commentEdit")->hasActiveFocus());
        write("这里为什么要计算？");
        QTest::qWait(50);
        const QQuickItem* keep = item("keepComment");  // 按钮没有被挡住
        QVERIFY(keep && keep->mapToScene({0, keep->height()}).y() <= item("summary")->mapToScene({0, 0}).y());
        shot("review-writing");
        QTest::keyClick(win_, Qt::Key_Return, Qt::ControlModifier);
        QTRY_COMPARE(items("note").size(), 1);
        clickItem(lines("第二段"));
        QTRY_VERIFY(item("commentEdit") && item("commentEdit")->hasActiveFocus());
        write("写详细一些");  // 直接提交，没有按确定的也算在内

        // 关闭窗口再打开，意见还在；agent 继续修改，意见跟着那一行移动
        QTest::keyClick(win_, Qt::Key_Return, Qt::ControlModifier);
        QTRY_COMPARE(items("note").size(), 2);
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
        write("第三条");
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
        write("x");
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTRY_VERIFY(!closingPanel().isEmpty());
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(result("again.txt").contains("\"cancelled\""));
        QVERIFY2(problem().isEmpty(), qPrintable(problem()));

        // 用户自己从工具栏打开，写好的意见填入 agent 的终端，不会自动按回车
        QTRY_VERIFY(findView());
        click("button-review");
        QTRY_VERIFY(item("review") && lines("第二段"));
        clickItem(lines("第二段"));
        QTRY_VERIFY(item("commentEdit") && item("commentEdit")->hasActiveFocus());
        write("改短");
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
        QTRY_VERIFY(!item("agentGuide"));
        QTRY_VERIFY(findView());
        QVERIFY(!QFile::exists(file));
        engine_.reset();
        openWindowAt(shell);  // 没有回答，再次询问
        QTRY_VERIFY(item("agentGuide"));
        click("guide-install");
        QTRY_VERIFY(QFile::exists(file));
        QTRY_VERIFY(!item("agentGuide"));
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
        QVERIFY(!item("review"));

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
        QVERIFY(!item("review"));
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

    void cleanupTestCase() {
        engine_.reset();
        QProcess::execute(QCoreApplication::applicationDirPath() + "/cerdr", {"stop"});
    }
};

QTEST_MAIN(WindowTest)
#include "window_test.moc"
