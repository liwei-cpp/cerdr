// 外观：主题改变后，各处的颜色、字体和图标一起变化。
#include <QSignalSpy>

#include "icon.h"
#include "theme.h"
#include "window_test.h"

namespace {

// 没有许可证的布局不能放进仓库，这里只用相近的颜色：深蓝加金色
const char* kNight = R"({ "background": "#0e1426", "text": "#e8dcc0", "accent": "#c9a961" })";

}  // namespace

class AppearanceTest : public WindowTest {
    Q_OBJECT
    Theme* theme() const { return CerdrApi::of(engine_.get())->theme(); }
    void setTheme(const QString& json) {  // json 为空时恢复默认的
        write("settings.json", json.isEmpty() ? "{}" : "{ \"theme\": " + json + " }");
    }
    QColor at(QQuickItem* i, QPointF p) const { return win_->grabWindow().pixelColor(i->mapToScene(p).toPoint()); }
    // 元素所在的范围内，与 color 相同的点有多少
    int count(QQuickItem* i, const QColor& color) const {
        const QImage image = win_->grabWindow();
        const QRect r = i->mapRectToScene(i->boundingRect()).toRect().intersected(image.rect());
        int n = 0;
        for (int y = r.top(); y <= r.bottom(); ++y)
            for (int x = r.left(); x <= r.right(); ++x) n += image.pixelColor(x, y) == color;
        return n;
    }
    Icon* icon() const {  // 工具栏上的一个
        for (QQuickItem* i : allItems(win_->contentItem()))
            if (auto* found = qobject_cast<Icon*>(i); found && found->ready() && found->isVisible()) return found;
        return nullptr;
    }

private slots:
    void init() {
        QTRY_VERIFY(findView());
        setTheme({});
        QTRY_VERIFY(theme()->dark());
        QTRY_COMPARE(view_->background(), QColor("#1e1e1e"));
    }

    // 连接之前使用的颜色与自带的 dark 相同
    void defaults() {
        const Theme before;
        for (int i = Theme::staticMetaObject.propertyOffset(); i < Theme::staticMetaObject.propertyCount(); ++i) {
            const QMetaProperty p = Theme::staticMetaObject.property(i);
            QCOMPARE(p.read(&before), p.read(theme()));
        }
    }

    void follows() {
        run("printf '\\033[31mred\\033[0m \\033[42mgreen\\033[0m plain'; cat");
        QTRY_VERIFY(shows("plain"));
        const auto background = [&] { return at(view_, {view_->width() - 5, view_->height() - 5}); };
        QCOMPARE(background(), QColor("#1e1e1e"));
        QVERIFY(count(view_, QColor("#d4d4d4")) > 5);
        QTRY_VERIFY(icon());
        const auto drawn = [&] { return count(icon(), theme()->icon()); };
        QTRY_VERIFY(drawn() > 3);

        setTheme("\"light\"");
        QTRY_COMPARE(background(), QColor("#ffffff"));
        QVERIFY(!theme()->dark());
        QTRY_VERIFY(count(view_, theme()->terminalText()) > 5);  // 内容没有变的行也重画了
        QCOMPARE(count(view_, QColor("#d4d4d4")), 0);
        QTRY_VERIFY(drawn() > 3);
        QCOMPARE(at(win_->contentItem(), {3, win_->height() - 60.0}), theme()->sidebar());

        // 选中的底色
        const QPoint from = view_->mapToScene(view_->cellRect(0, 0).center()).toPoint();
        QTest::mouseDClick(win_, Qt::LeftButton, {}, from);
        QTRY_VERIFY(count(view_, theme()->terminalSelection()) > 20);
    }

    // 缩放只改变这个窗口的字号；主题中的字号没有变时一直保留
    void fonts() {
        QCOMPARE(theme()->terminalFontSize(), 11.0);
        const qreal cell = view_->cellRect(0, 0).height();
        QTest::keyClick(win_, Qt::Key_Plus, Qt::ControlModifier);
        QTRY_COMPARE(theme()->terminalFontSize(), 12.0);
        setTheme(kNight);
        QTRY_COMPARE(theme()->background(), QColor("#0e1426"));
        QCOMPARE(theme()->terminalFontSize(), 12.0);
        setTheme(R"({ "terminalFontSize": 16, "fontSize": 17 })");
        QTRY_COMPARE(theme()->terminalFontSize(), 16.0);
        QTRY_VERIFY(view_->cellRect(0, 0).height() > cell * 1.3);
        QCOMPARE(theme()->fontSize(), 17);
        QCOMPARE(theme()->smallFontSize(), 15);
    }

    // 图标：currentColor 换成给出的颜色，其它颜色不变，没有的文件不显示
    void icons() {
        write("icons/a.svg", "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 20 10\"><path fill=\"currentColor\" d=\"M0 0h10v10H0z\"/>"
                             "<path fill=\"#00ff00\" d=\"M10 0h10v10H10z\"/></svg>");
        QQmlComponent component(engine_.get());
        component.setData("import Cerdr\nIcon { width: 40; height: 40; z: 100 }", {});
        std::unique_ptr<QObject> made(component.create());
        auto* i = qobject_cast<Icon*>(made.get());
        QVERIFY2(i, qPrintable(component.errorString()));
        i->setParentItem(win_->contentItem());
        QVERIFY(!i->ready());
        QSignalSpy ready(i, &Icon::readyChanged);
        i->setSource(QUrl::fromLocalFile(config() + "/icons/a.svg"));
        QVERIFY(i->ready());
        QCOMPARE(ready.size(), 1);
        // 20×10 的图放进 40×40，上下留空
        QCOMPARE(at(i, {10, 20}), theme()->icon());
        QCOMPARE(at(i, {30, 20}), QColor("#00ff00"));
        QVERIFY(at(i, {10, 4}) != theme()->icon());
        i->setColor("#ff0000");
        QCOMPARE(at(i, {10, 20}), QColor("#ff0000"));
        QCOMPARE(at(i, {30, 20}), QColor("#00ff00"));
        i->resetColor();
        setTheme("\"light\"");
        QTRY_COMPARE(at(i, {10, 20}), theme()->icon());
        i->setSource(QUrl::fromLocalFile(config() + "/icons/none.svg"));
        QVERIFY(!i->ready());
        i->setSource({});
        QVERIFY(!i->ready());
    }

    // 浅色的主题打开窗口时，不先闪过深色：连接到后台之前就用上次的。记下的内容坏了也能打开
    void noFlash() {
        setTheme("\"light\"");
        QTRY_VERIFY(!theme()->dark());
        const auto first = [&](bool safe) {  // 刚建立、还没有处理任何消息时的颜色
            QQmlApplicationEngine other;
            other.setInitialProperties({{"safe", safe}});
            other.loadFromModule("Cerdr.Shell", "Main");
            auto* w = qobject_cast<QQuickWindow*>(other.rootObjects().value(0));
            return w && w->isVisible() && !CerdrApi::of(&other)->link()->ready() ? w->color() : QColor();
        };
        QCOMPARE(first(false), QColor("#ffffff"));
        QCOMPARE(first(true), QColor("#1e1e1e"));
        write("../state/window-theme.json", "{ \"background\": 5, \"text\": ");
        QCOMPARE(first(false), QColor("#1e1e1e"));
        win_->requestActivate();
        QTRY_VERIFY(win_->isActive());
    }

    // 截图供人查看：设置 CERDR_SHOTS
    void looks_data() {
        QTest::addColumn<QString>("json");
        QTest::newRow("dark") << "";
        QTest::newRow("light") << "\"light\"";
        QTest::newRow("night") << kNight;
        QTest::newRow("large") << R"({ "base": "light", "fontSize": 18 })";
    }
    void looks() {
        if (qEnvironmentVariableIsEmpty("CERDR_SHOTS")) QSKIP("没有设置 CERDR_SHOTS");
        QFETCH(QString, json);
        const auto save = [&](const char* what) {
            QTest::qWait(150);
            shot((QByteArray(what) + "-" + QTest::currentDataTag()).constData());
        };
        const QString repo = dir_.path() + "/repo-" + QTest::currentDataTag();
        const auto git = [&](const QStringList& args) { return QProcess::execute("git", QStringList{"-C", repo, "-c", "user.name=t", "-c", "user.email=t@t"} + args); };
        write("../" + QDir(dir_.path()).relativeFilePath(repo) + "/main.py", "import os\n\ndef hello(name):\n    print(\"hello\", name)\n\nhello(\"a\")\n");
        QCOMPARE(git({"init", "-q"}), 0);
        QCOMPARE(git({"add", "."}), 0);
        QCOMPARE(git({"commit", "-qm", "1"}), 0);
        write("../" + QDir(dir_.path()).relativeFilePath(repo) + "/main.py", "import os\n\ndef hello(name, twice=False):\n    # 说明\n    print(\"hello\", name)\n\nhello(\"b\")\n");
        setTheme(json);
        run(report("state=blocked:kind=permission:app=demo:msg=cm0gLXJmIGJ1aWxk") + "cat");
        workspaces_->create({{"folder", repo}, {"command", report("state=working") +
            "for i in 0 1 2 3 4 5 6 7; do printf \"\\033[3${i}m color$i \\033[9${i}m bright$i \\033[0;4${i}m back$i \\033[0m\\n\"; done; printf '\\033[1mbold\\033[0m \\033[2mfaint\\033[0m plain\\n'; cat"}});
        QTRY_VERIFY(findView() && shows("faint"));
        CerdrApi* api = CerdrApi::of(engine_.get());
        api->call("diff.view", {{"repo", repo}});
        QTRY_VERIFY(item("changes"));
        api->call("text.edit", {{"file", repo + "/main.py"}, {"line", 3}});
        QTRY_VERIFY(item("editorPage"));
        QTRY_VERIFY(item("editorPage")->property("loadProgress").toInt() == 100);
        QTest::qWait(1200);
        save("work");
        QTest::keyClick(win_, Qt::Key_N, kCtrlShift);
        save("new");
        QTest::keyClick(win_, Qt::Key_Escape);
        QTest::keyClick(win_, Qt::Key_P, kCtrlShift);
        QTRY_VERIFY(item("modFilter"));
        save("menu");
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("modFilter"));  // 机器忙时要等一会儿，否则下面关闭的是它
        view_->forceActiveFocus();
        QTRY_VERIFY(view_->hasActiveFocus());
        QTest::keyClick(win_, Qt::Key_W, kCtrlShift);
        QTRY_VERIFY(!closingPanel().isEmpty());
        save("close");
        setClosing(nullptr);
    }
};

CERDR_TEST_MAIN(AppearanceTest)
#include "appearance_test.moc"
