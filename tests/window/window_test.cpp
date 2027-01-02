#include "window_test.h"

#include <QClipboard>
#include <QDirIterator>
#include <QInputMethodEvent>
#include <QMimeData>
#include <QQmlContext>
#include <QQmlExpression>
#include <QRegularExpression>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>

#include "translator.h"

void copyImage(const QImage& image, const QString& text) {
    auto* data = new QMimeData;
    data->setImageData(image);
    if (!text.isEmpty()) data->setText(text);
    QGuiApplication::clipboard()->setMimeData(data);
}

void copyFiles(const QStringList& files) {
    auto* data = new QMimeData;
    QList<QUrl> urls;
    for (const QString& file : files) urls << QUrl::fromLocalFile(file);
    data->setUrls(urls);
    data->setText(files.join('\n'));
    QGuiApplication::clipboard()->setMimeData(data);
}

QStringList WindowTest::idsOf(const QList<WorkspaceInfo*>& list) {
    QStringList out;
    for (const WorkspaceInfo* w : list) out << w->id();
    return out;
}

WorkspaceInfo* WindowTest::workspace(const QString& id) const {
    for (WorkspaceInfo* w : workspaces_->order())
        if (w->id() == id) return w;
    return nullptr;
}

TerminalInfo* WindowTest::info(const QString& id) const {
    static TerminalInfo none("", nullptr);
    const WorkspaceInfo* w = workspace(id);
    return w && w->terminal() ? w->terminal() : &none;
}

QStringList WindowTest::headings() const {
    QList<QQuickItem*> found = items("group");
    std::ranges::sort(found, {}, [](const QQuickItem* i) { return i->y(); });
    QStringList out;
    for (const QQuickItem* i : found) out << i->property("text").toString();
    return out;
}

QStringList WindowTest::agentLines() const {
    QMap<qreal, QString> lines;
    for (const char* name : {"agentGroup", "agentName", "agentState"})
        for (const QQuickItem* i : items(name))
            if (const QString text = i->property("text").toString(); i->isVisible() && !text.isEmpty()) {
                QString& line = lines[std::round(i->mapToScene({0, i->baselineOffset()}).y())];
                line += line.isEmpty() ? text : ' ' + text;
            }
    return lines.values();
}

QColor WindowTest::dot(const QString& id) const {
    const QQuickItem* mark = item("mark-" + id);
    return mark && mark->isVisible() ? mark->property("color").value<QColor>() : Qt::transparent;
}

QString WindowTest::closing() const {
    return idOf(qobject_cast<WorkspaceInfo*>(win_->property("asking").value<QObject*>()));
}

QString WindowTest::closingPanel() const {
    const auto* p = qobject_cast<PanelInfo*>(win_->property("asking").value<QObject*>());
    return p ? p->id() : QString();
}

QString WindowTest::question() const {
    if (!item("question") || !item("question")->isVisible()) return {};
    QStringList lines{textOf("questionTitle")};
    for (const QQuickItem* i : items("questionReason")) lines << i->property("text").toString();
    return lines.join('\n');
}

// Repeater 创建的元素没有 QObject 上的父子关系，因此沿画面的层次查找
QList<QQuickItem*> WindowTest::items(const QString& name, QQuickItem* from) const {
    QList<QQuickItem*> found;
    for (QQuickItem* i : (from ? from : win_->contentItem())->childItems()) {
        if (i->objectName() == name) found << i;
        found << items(name, i);
    }
    return found;
}

QQuickItem* WindowTest::item(const QString& name) const {
    const QList<QQuickItem*> all = items(name);
    for (QQuickItem* i : all)
        if (i->isVisible()) return i;
    return all.value(0);
}

QList<QQuickItem*> WindowTest::allItems(QQuickItem* from) {
    QList<QQuickItem*> all{from};
    for (qsizetype i = 0; i < all.size(); ++i) all += all[i]->childItems();
    return all;
}

QString WindowTest::textOf(const char* name) const {
    const QQuickItem* i = item(name);
    return i && i->isVisible() ? i->property("text").toString() : QString();
}

QStringList WindowTest::untranslated() const {
    static const QRegularExpression han("[\\x{3000}-\\x{303f}\\x{3400}-\\x{9fff}\\x{ff00}-\\x{ffef}]");
    QStringList all;
    for (QQuickItem* i : allItems(win_->contentItem())) {
        if (!i->isVisible() || i->width() <= 0) continue;
        const QString text = i->property("text").toString();
        if (text.isEmpty() || text == "中文") continue;  // 设置中每种语言用它自己的文字写
        if (text.contains("QMLTYPE") || text.contains("undefined")) all += "填错了内容：" + text;
        else if (text.contains(han)) all += "没有翻译：" + text;
        else if (i->property("truncated").toBool() && !text.contains('/')) all += "放不下：" + text;
    }
    all.removeDuplicates();
    return all;
}

// 新出现的元素到绘制时才排好位置，因此先绘制一次。列表的各行还会移动一小段时间，等它停下来
QPoint WindowTest::middle(const QString& name) {
    QPoint last(-1, -1);
    for (int tries = 0; tries < 50; ++tries) {
        win_->grabWindow();
        QQuickItem* i = item(name);
        if (!i) return {-1, -1};
        const QPoint at = i->mapToScene({i->width() / 2, i->height() / 2}).toPoint();
        if (tries > 0 && at == last) break;
        last = at;
        QTest::qWait(30);
    }
    return last;
}

QQuickItem* WindowTest::inBar(const QString& mod, const QString& name) const {
    for (QQuickItem* bar : items("panelBar"))
        if (const auto* p = bar->property("target").value<PanelInfo*>(); p && p->mod() == mod && bar->isVisible())
            return items(name, bar).value(0);
    return nullptr;
}

void WindowTest::clickBar(const QString& mod, const QString& name) {
    win_->grabWindow();
    const QQuickItem* i = inBar(mod, name);
    QVERIFY2(i && i->isVisible(), qPrintable(mod + " 的标题栏上没有 " + name));
    QTest::mouseClick(win_, Qt::LeftButton, {}, i->mapToScene({i->width() / 2, i->height() / 2}).toPoint());
}

QVariant WindowTest::askPage(const QString& page, const QString& code) {
    QQuickItem* const web = item(page);
    if (!web || !web->property("ready").toBool()) return "还没有准备好";
    // 应答可能在这里返回以后才到，因此由 JS 保管接收它的对象
    auto* const answer = new Answer;
    const QJSValue kept = engine_->newQObject(answer);
    QQmlContext context(qmlContext(web));
    context.setContextProperty("code", code);
    context.setContextProperty("done", QVariant::fromValue(engine_->evaluate("answer => r => answer.set(r)").call({kept})));
    QQmlExpression run(&context, web, "view.runJavaScript(code, done)");
    run.evaluate();
    if (run.hasError()) return run.error().toString();
    // 有一次没有应答以后不再久等，否则反复询问时迟迟不结束
    for (int i = 0; i < (silent_ ? 5 : 300) && !answer->got; ++i) QTest::qWait(10);
    if (!answer->got && !silent_) {
        const QString pid = web->property("view").value<QQuickItem*>()->property("renderProcessPid").toString();
        QProcess p;
        p.start("ps", {"-o", "pid,stat,pcpu,etimes,time,wchan:24", "-p", pid});
        p.waitForFinished();
        qWarning().noquote() << "网页没有应答：" << code.left(60) << pid << p.readAll();
    }
    silent_ = !answer->got;
    return answer->got ? answer->value : QVariant("没有应答");
}

void WindowTest::stopServer() {
    QCOMPARE(QProcess::execute(QCoreApplication::applicationDirPath() + "/cerdr", {"stop"}), 0);
    QTRY_VERIFY(item("disconnected")->isVisible());
}

QImage WindowTest::shot(const char* name) {
    const QImage image = screenshot();
    if (const QString d = qEnvironmentVariable("CERDR_SHOTS"); !d.isEmpty()) image.save(d + "/" + name + ".png");
    return image;
}

// 不显示窗口、用显卡绘制并且电脑很忙时，偶尔整个窗口都截不到画面，得到的是显存里残留的内容，大部分是透明的，或者全黑。
static bool isPicture(const QImage& image) {
    bool black = true;  // 界面的底色不是纯黑
    for (int y = 0; y < image.height(); y += 7)
        for (int x = 0; x < image.width(); x += 7) {
            const QColor c = image.pixelColor(x, y);
            if (c.alpha() != 255) return false;
            black = black && c == QColor(Qt::black);
        }
    return !black;
}

// 从某一刻起一直截不到时，再截多少次也没有用，要重新建立窗口。不这样做时，会当成画面上真的有这些颜色
QImage WindowTest::screenshot() const {
    QImage image = win_->grabWindow();
    for (int tries = 0; tries < 6 && !isPicture(image); ++tries) {
        qWarning("截到的不是窗口的画面，重新建立");
        win_->destroy();
        win_->show();
        if (!QTest::qWaitForWindowExposed(win_)) continue;  // 还没有准备好时截图，Qt 会崩溃
        win_->requestActivate();
        image = win_->grabWindow();
    }
    return image;
}

void WindowTest::checkPicture() { QVERIFY2(isPicture(screenshot()), "截不到窗口的画面"); }

void WindowTest::openWindow(bool safe) {
    Translator::start();  // 与真正的程序相同，每次打开时重新决定用哪种语言
    engine_ = std::make_unique<QQmlApplicationEngine>();
    engine_->setInitialProperties({{"safe", safe}, {"folder", QDir::currentPath()}, {"width", size_.width()}, {"height", size_.height()}});
    engine_->loadFromModule("Cerdr.Shell", "Main");
    QVERIFY(!engine_->rootObjects().isEmpty());
    win_ = qobject_cast<QQuickWindow*>(engine_->rootObjects().first());
    workspaces_ = CerdrApi::of(engine_.get())->workspaces();
    connect(CerdrApi::of(engine_.get()), &CerdrApi::notified, this, [this](const QString& text) { notices_.append(text); });
    checkPicture();
    win_->requestActivate();
    QTRY_VERIFY(item("newWorkspace") || findView());
    if (current().isEmpty()) {
        shot("new");
        QTest::keyClick(win_, Qt::Key_T, kCtrlShift);
    }
    QTRY_VERIFY(findView());
}

void WindowTest::openWindowAt(const QString& id) {
    engine_ = std::make_unique<QQmlApplicationEngine>();
    engine_->loadFromModule("Cerdr.Shell", "Main");
    win_ = qobject_cast<QQuickWindow*>(engine_->rootObjects().value(0));
    QVERIFY(win_);
    workspaces_ = CerdrApi::of(engine_.get())->workspaces();
    checkPicture();
    win_->requestActivate();
    QTRY_COMPARE(current(), id);
}

QString WindowTest::focused() const {
    QStringList path;
    for (const QQuickItem* i = win_->activeFocusItem(); i; i = i->parentItem())
        path << QString::fromLatin1(i->metaObject()->className()) + (i->objectName().isEmpty() ? "" : ":" + i->objectName());
    return QStringLiteral("窗口%1，键盘在 %2").arg(win_->isActive() ? "在使用" : "没有在使用", path.mid(0, 6).join(" < "));
}

bool WindowTest::findView() {
    view_ = nullptr;
    for (QQuickItem* i : items("terminal"))
        if (auto* v = qobject_cast<TerminalView*>(i); v->isVisible() && v->term() == info(current())->address()) view_ = v;
    return view_ && view_->hasActiveFocus();
}

// 下半格中有一行像素从头到尾都是同一种颜色，并且不是背景
bool WindowTest::underlined(TerminalView* v, int x, int y) {
    const QImage image = screenshot();
    const QRect r = v->mapRectToScene(v->cellRect(x, y)).toRect();
    for (int py = r.center().y(); py <= r.bottom(); ++py) {
        const QColor c = image.pixelColor(r.left(), py);
        bool all = c != v->background();
        for (int px = r.left(); px < r.right(); ++px) all = all && image.pixelColor(px, py) == c;
        if (all) return true;
    }
    return false;
}

void WindowTest::clickLink(int x, int y) {
    const QPoint at = view_->mapToScene(view_->cellRect(x, y).center()).toPoint();
    const auto ready = [&] {  // 重新建立窗口以后，要再移动一次鼠标
        QTest::mouseEvent(QTest::MouseMove, win_, Qt::NoButton, {}, at);
        return underlined(view_, x, y);
    };
    QTRY_VERIFY(ready());
    QTest::mouseClick(win_, Qt::LeftButton, Qt::ControlModifier, at);
}

void WindowTest::type(const QString& s) {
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

void WindowTest::run(const QString& command) {
    const QString before = current();
    workspaces_->create({{"command", command}, {"folder", "/"}});
    QTRY_VERIFY(current() != before && findView());
}

void WindowTest::press(const QString& keys) {
    const QKeySequence all = QKeySequence::fromString(keys, QKeySequence::PortableText);
    QVERIFY2(all.count() == 1 && all[0].key() != Qt::Key_unknown, qPrintable(keys));
    const Qt::Key key = all[0].key();
    QTest::keyClick(win_, key == Qt::Key_Enter ? Qt::Key_Return : key, all[0].keyboardModifiers());  // 说的是主键盘上的
}

QStringList WindowTest::offered() const {
    QStringList all;
    const PanelInfo* p = CerdrApi::of(engine_.get())->activePanel;
    for (const QVariant& s : p ? p->shortcuts() : QVariantList()) all += s.toMap()["keys"].toStringList();
    return all;
}

QString WindowTest::report(const char* fields) {
    return QStringLiteral("printf '\\033]7501;%1\\007'; ").arg(fields);
}

QString WindowTest::state() const {
    const auto run = [](const QStringList& args) {
        QProcess p;
        p.start(QCoreApplication::applicationDirPath() + "/cerdr", args);
        p.waitForFinished(3000);
        return QString::fromUtf8(p.readAllStandardOutput() + p.readAllStandardError()).trimmed();
    };
    QStringList panels;
    if (WorkspaceInfo* w = workspaces_->current())
        for (const QObject* o : w->panels()->items()) {
            const auto* p = static_cast<const PanelInfo*>(o);
            panels.append(p->mod() + (p->hidden() ? "（隐藏）" : ""));
        }
    const QString shown = "\n面板: " + panels.join(", ") + "\n出现过的提示: " + notices_.join(" | ");
    if (!view_) return "没有终端\nls: " + run({"ls"}) + shown;
    ServerLink* l = view_->link();
    return QStringLiteral("term=%1 grid=%2x%3 ready=%4 error=%5 problem=%6\nls: %7\nread: %8")
        .arg(view_->term()).arg(view_->columns()).arg(view_->rows()).arg(l && l->ready())
        .arg(l ? l->error() : "", problem(), run({"ls"}),
             run({"read", view_->term()})) + shown;
}

void WindowTest::write(const QString& path, const QString& content) const {
    const QString full = config() + '/' + path;
    QDir().mkpath(QFileInfo(full).path());
    QFile f(full);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(content.toUtf8());
}

void WindowTest::copyTree(const QString& from, const QString& to) const {
    for (QDirIterator all(from, QDir::Files, QDirIterator::Subdirectories); all.hasNext();) {
        const QString file = all.next(), target = config() + '/' + to + file.mid(from.size());
        QDir().mkpath(QFileInfo(target).path());
        QFile::remove(target);  // 不能直接覆盖正在使用的动态库
        QVERIFY(QFile::copy(file, target));
    }
}

void WindowTest::installMod(const QString& id, const QString& fields, const QString& qml) const {
    write("mods/" + id + "/Main.qml", "import QtQuick\nimport Cerdr\n" + qml);
    write("mods/" + id + "/mod.json",
          QStringLiteral("{\"id\": \"%1\", \"title\": \"%1\", \"main\": \"Main.qml\", %2}").arg(id, fields));
}

void WindowTest::openPanel(const QJsonObject& what) {
    QJsonObject p = what;
    p["workspace"] = current();
    QString error = "没有应答";
    CerdrApi::of(engine_.get())->link()->request("panel.open", p, [&](const QJsonObject&, const QString& e) { error = e; });
    QTRY_COMPARE(error, QString());
}

void WindowTest::initTestCase() {
    qputenv("CERDR_DIR", dir_.path().toUtf8() + "/run");
    qputenv("CERDR_CONFIG_DIR", config().toUtf8());
    qputenv("CERDR_STATE_DIR", dir_.path().toUtf8() + "/state");
    qputenv("CLAUDE_CONFIG_DIR", dir_.path().toUtf8() + "/claude");  // 不能碰用户真正的设置
    if (const QStringList size = qEnvironmentVariable("CERDR_TEST_SIZE").split('x'); size.size() == 2) size_ = {size[0].toInt(), size[1].toInt()};
    if (const QString font = qEnvironmentVariable("CERDR_TEST_FONT"); !font.isEmpty())
        write("settings.json", "{\"theme\": {\"terminalFont\": \"" + font + "\"}}");
    // 测试不能真的出声，用什么也不做的程序代替
    write("../silent/pw-play", "#!/bin/sh\n");
    QFile::setPermissions(dir_.path() + "/silent/pw-play", QFile::ReadOwner | QFile::ExeOwner);
    qputenv("PATH", (dir_.path() + "/silent:" + qEnvironmentVariable("PATH")).toUtf8());
    // 有的系统中 /bin/sh 是 dash，没有命令行编辑，与用户平时用的不同
    const QString bash = QStandardPaths::findExecutable("bash"), shell = dir_.path() + "/silent/sh";
    qputenv("SHELL", !bash.isEmpty() && QFile::link(bash, shell) ? shell.toUtf8() : "/bin/sh");
    qputenv("PS1", "$ ");
    qputenv("ENV", "");
    qputenv("LC_ALL", "C.UTF-8");
    qputenv("LANGUAGE", "zh");  // 测试中查找的是中文，与电脑用什么语言无关
    TerminalView::heldModifiers = &QGuiApplication::keyboardModifiers;
    openWindow();
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY2(shows("$"), qPrintable(state()));
}

void WindowTest::cleanupTestCase() {
    engine_.reset();
    QProcess::execute(QCoreApplication::applicationDirPath() + "/cerdr", {"stop"});
}
