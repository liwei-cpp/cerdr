// agent 列表：排列，与工作区列表的关系，以及只有工作区列表的 layout。
#include "window_test.h"

#include <QImageReader>

class AgentsTest : public WindowTest {
    Q_OBJECT

    CerdrApi* api() const { return CerdrApi::of(engine_.get()); }
    static QString panelOf(const AgentInfo* a) { return a->panel()->id(); }
    AgentInfo* agent(const QString& panel) const {
        for (QObject* o : api()->agents()->items())
            if (auto* a = static_cast<AgentInfo*>(o); panelOf(a) == panel) return a;
        return nullptr;
    }
    // 列表中的一项：正在使用的 selected，所在的工作区正在显示的 hovered
    bool deep(const QString& panel) const { return item("agent-" + panel)->property("selected").toBool(); }
    bool lit(const QString& panel) const { return item("agent-" + panel)->property("hovered").toBool(); }
    // 在当前的工作区里再运行一个 agent，返回它的面板
    QString beside(const QString& command) {
        const qsizetype before = workspaces_->current()->agents().size();
        api()->call("terminal.open", {{"command", command}});
        return QTest::qWaitFor([&] { return workspaces_->current()->agents().size() > before; }, 8000)
                   ? panelOf(workspaces_->current()->agents().constLast()) : QString();
    }
    static QString named(const char* name, const char* status, const char* rest = "cat") {
        return QString("printf '\\033]2;%1\\007'; ").arg(name) + report(status) + rest;
    }
    void answer(const QString& panel, const QString& text) {
        view_->link()->send({{"t", "term.text"}, {"term", agent(panel)->terminal()->address()}, {"text", text}});
    }
    // 像 Claude Code 那样运行 cerdr hook，每次读入一行“事件 模型 思考强度”，最后一项可以没有
    QString hooks() {
        const QString in = dir_.path() + "/in.json", log = dir_.path() + "/log.jsonl";
        write("../log.jsonl", R"({"type":"assistant","message":{"model":"m","usage":{"input_tokens":4,"cache_creation_input_tokens":900,"cache_read_input_tokens":37000}}})" "\n");
        return QString("while read event model effort; do printf '{\"hook_event_name\":\"%s\",\"session_id\":\"abc\",\"transcript_path\":\"%1\",\"model\":\"%s\",\"effort\":{\"level\":\"%s\"}}' "
                       "$event $model \"$effort\" > '%2'; \"$CERDR_CLI\" hook < '%2'; done").arg(log, in);
    }

private slots:
    void init() { QTest::mouseMove(win_, {700, 400}); }

    void list() {
        const QString shell = current();
        QCOMPARE(agentLines(), QStringList());
        QVERIFY(item("noAgents") && item("noAgents")->isVisible());
        QTest::qWait(50);
        shot("no-agents");

        run(named("改名", "state=working:app=demo", "read x; ") + report("state=done:app=demo") + "cat");
        const QString first = current();
        QTRY_COMPARE(workspace(first)->agents().size(), 1);
        const QString rename = panelOf(workspace(first)->agents().constFirst());
        const QString analyse = beside(named("分析", "state=idle:app=demo"));
        QVERIFY(!analyse.isEmpty());
        run(named("测试", "state=blocked:kind=permission:app=demo:msg=cm0gLXJmIGJ1aWxk", "read x; ") + report("state=working:app=demo") + "cat");
        const QString second = current();
        QTRY_COMPARE(workspace(second)->agents().size(), 1);
        const QString test = panelOf(workspace(second)->agents().constFirst());
        QTRY_COMPARE(agentLines(), QStringList({"等你处理", "测试 等你许可", "工作中", "改名", "空闲", "分析"}));
        QVERIFY(!item("noAgents")->isVisible());
        QCOMPARE(items("agentPlace").size(), 3);

        // 两个列表都看现在是哪个工作区
        QTRY_VERIFY(deep(test));
        QVERIFY(!lit(rename) && !lit(analyse));
        workspace(shell)->select();
        QTRY_VERIFY(current() == shell && findView());
        QTRY_VERIFY(!deep(test) && !lit(test));
        QTest::qWait(150);
        click("agent-" + analyse);
        QTRY_COMPARE(current(), first);
        QTRY_VERIFY(deep(analyse) && !deep(rename) && lit(rename) && !lit(test));
        QTRY_VERIFY(item("row-" + first)->property("selected").toBool());
        QTest::mouseMove(win_, {700, 400});
        QTest::qWait(50);
        shot("two-lists");
        click("agent-" + rename);
        QTRY_VERIFY(deep(rename) && !deep(analyse) && lit(analyse));
        click("name-" + second);
        QTRY_VERIFY(current() == second && deep(test) && !lit(rename));

        // 状态变化时移到另一组，工作区的位置不变
        const QStringList order = this->order();
        workspace(shell)->select();
        QTRY_VERIFY(findView());
        answer(rename, "\n");
        QTRY_COMPARE(agentLines(), QStringList({"等你处理", "测试 等你许可", "已完成", "改名", "空闲", "分析"}));
        answer(test, "\n");
        QTRY_COMPARE(agentLines(), QStringList({"已完成", "改名", "工作中", "测试", "空闲", "分析"}));
        QCOMPARE(this->order(), order);
        QCOMPARE(dot(first), api()->theme()->done());
        QTest::qWait(150);
        click("agent-" + rename);  // 看过以后变为空闲
        QTest::mouseMove(win_, {700, 400});
        QTRY_COMPARE(agentLines(), QStringList({"工作中", "测试", "空闲", "改名", "分析"}));

        // 右键改名和关闭，鼠标移上去时右边是关闭
        QTest::qWait(150);
        QTest::mouseClick(win_, Qt::RightButton, {}, middle("agent-" + analyse));
        QTRY_VERIFY(item("agentMenu")->isVisible());
        QTest::qWait(50);
        shot("agent-menu");
        QTest::keyClick(win_, Qt::Key_Down);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_VERIFY(!item("agentMenu")->isVisible());
        for (const char c : {'s', 't', 'u', 'd', 'y'}) QTest::keyClick(win_, c);
        QTest::keyClick(win_, Qt::Key_Return);
        QTest::mouseMove(win_, {700, 400});
        QTRY_COMPARE(agentLines().constLast(), "study");
        QTRY_VERIFY(win_->activeFocusItem() && win_->activeFocusItem()->objectName() == "terminal");
        QTest::mouseMove(win_, middle("agent-" + analyse));
        QTRY_COMPARE(agentLines().constLast(), "study ✕");
        const QPointF right = item("agent-" + analyse)->mapToScene({item("agent-" + analyse)->width() - 16, 15});
        QTest::mouseClick(win_, Qt::LeftButton, {}, right.toPoint());
        QTRY_VERIFY(!question().isEmpty());
        agree();
        QTRY_COMPARE(agentLines(), QStringList({"工作中", "测试", "空闲", "改名"}));

        for (const QString& id : {first, second}) {
            workspaces_->closeNow(workspace(id));
            QTRY_VERIFY(!this->order().contains(id));
        }
        QTRY_COMPARE(current(), shell);
        QTRY_COMPARE(agentLines(), QStringList());
    }

    // 使用的模型，上下文用了多少
    void about() {
        const QString shell = current();
        run(named("分析", "state=working:app=demo", "") + hooks());
        const QString id = current();
        QTRY_COMPARE(workspace(id)->agents().size(), 1);
        const QString panel = panelOf(workspace(id)->agents().constFirst());
        QTRY_COMPARE(items("agentAbout").size(), 1);
        const auto text = [&] { return item("agentAbout")->property("text").toString(); };
        QCOMPARE(text(), "");
        const double alone = item("agentPlace")->width();
        QCOMPARE(agent(panel)->contextUsed(), -1);
        const QList<QStringList> names{{"claude-opus-4-8[1m]", "Opus 4.8"}, {"claude-sonnet-5", "Sonnet 5"}, {"claude-haiku-4-5-20251001", "Haiku 4.5"},
                                       {"my-model", "my-model"}, {"claude-opus-5-6", "Opus 5.6"}};
        for (const QStringList& n : names) {
            answer(panel, "SessionStart " + n[0] + "\n");
            QTRY_COMPARE(text(), n[1]);
        }
        answer(panel, "Stop claude-opus-5-6\n");
        QTRY_COMPARE(text(), "Opus 5.6 · 38k");
        QCOMPARE(agent(panel)->contextUsed(), 37904);
        QCOMPARE(agent(panel)->effort(), "");
        // 与工作区的名字在同一行，不重叠
        QTRY_VERIFY(item("agentPlace")->width() < alone - 60);
        QVERIFY(item("agentPlace")->mapToScene({item("agentPlace")->width(), 0}).x() < item("agentAbout")->mapToScene({0, 0}).x());
        QTest::qWait(50);
        shot("agent-about");
        // 放得下时写明思考强度
        answer(panel, "Stop claude-opus-5-6 max\n");
        QTRY_COMPARE(agent(panel)->effort(), "max");
        write("layouts/wide/layout.json", R"({ "title": "宽", "window": { "row": [{ "column": [{ "function": "workspace.list", "input": { "agents": false } }, { "function": "agent.list" }], "size": 400 }, { "content": true }] } })");
        write("settings.json", R"({ "layout": "wide" })");
        QTRY_VERIFY(item("agentAbout") && qRound(item("agent-" + panel)->width()) == 400);
        QTRY_COMPARE(text(), "Opus 5.6 · max · 38k");
        QVERIFY(item("agentAbout")->width() >= item("agentAbout")->implicitWidth());
        write("settings.json", "{}");
        QTRY_VERIFY(item("agentAbout") && qRound(item("agent-" + panel)->width()) == 250);
        answer(panel, "SessionStart " + QString(60, 'm') + "\n");  // 换了会话，还不知道用了多少
        QTRY_COMPARE(text(), QString(60, 'm'));
        QVERIFY(item("agentAbout")->width() < item("agent-" + panel)->width() * 0.61);
        workspaces_->closeNow(workspace(id));
        QTRY_COMPARE(current(), shell);
        QTRY_COMPARE(agentLines(), QStringList());
    }

    // agent 在等用户审阅时，它自己报告的仍是工作中
    void asking() {
        const QString shell = current();
        const QString folder = dir_.path() + "/code";
        QVERIFY(QDir().mkpath(folder));
        QCOMPARE(QProcess::execute("git", {"init", "-q", folder}), 0);
        write("../code/a.txt", "新的文件\n");
        run("cd '" + folder + "'; " + named("改代码", "state=working:app=demo", "read x; cerdr call diff.view --repo . --wait > /dev/null; cat"));
        const QString id = current();
        QTRY_COMPARE(workspace(id)->agents().size(), 1);
        const QString panel = panelOf(workspace(id)->agents().constFirst());
        const QString other = beside(named("别的", "state=working:app=demo"));
        workspace(shell)->select();
        QTRY_VERIFY(findView());
        QTRY_COMPARE(agentLines(), QStringList({"工作中", "改代码", "别的"}));
        answer(panel, "\n");
        QTRY_COMPARE(agentLines(), QStringList({"等你处理", "改代码", "工作中", "别的"}));  // 只有发起的那个
        QCOMPARE(agent(panel)->status()["text"].toString(), "请你审阅代码改动");
        QTest::qWait(150);
        shot("agent-asks");
        click("agent-" + panel);
        QTRY_COMPARE(current(), id);
        QTRY_VERIFY(item("changes"));
        QVERIFY(agent(panel)->asking());
        QTRY_VERIFY(deep(panel) && !deep(other));
        QTRY_VERIFY(findView());  // 键盘在发起的 agent 这里
        QCOMPARE(view_->term(), agent(panel)->terminal()->address());
        click("summary");  // 在审阅里工作时，仍然算在用发起的那个 agent
        QTRY_VERIFY(agent(panel)->asking()->active() && !agent(panel)->panel()->active());
        QVERIFY(deep(panel) && !deep(other));
        CerdrApi::of(engine_.get())->link()->send({{"t", "term.text"}, {"term", agent(panel)->terminal()->address()}, {"text", "\x03"}});
        QTRY_COMPARE(agent(panel) ? agent(panel)->asking() : nullptr, nullptr);
        workspaces_->closeNow(workspace(id));
        QTRY_COMPARE(current(), shell);
        QTRY_COMPARE(agentLines(), QStringList());
    }

    // 没有 agent 列表的 layout，在每个工作区下面列出来
    void inside() {
        const QString shell = current();
        write("layouts/one/layout.json", "{ \"title\": \"一个列表\", \"window\": { \"row\": [{ \"function\": \"workspace.list\", \"size\": 250 }, { \"content\": true }] } }");
        write("settings.json", "{ \"layout\": \"one\" }");
        QTRY_VERIFY(!item("noAgents"));
        const double alone = item("row-" + shell)->height();
        run(named("改名", "state=working:app=demo"));
        const QString first = current();
        QTRY_COMPARE(workspace(first)->agents().size(), 1);
        const QString rename = panelOf(workspace(first)->agents().constFirst());
        const QString test = beside(named("测试", "state=blocked:kind=permission:app=demo:msg=cm0gLXJmIGJ1aWxk"));
        QTRY_COMPARE(agentLines(), QStringList({"改名 工作中", "测试 等你许可"}));
        QVERIFY(item("row-" + first)->height() > alone + 50);
        workspace(shell)->select();
        QTRY_VERIFY(current() == shell && findView());
        QTest::qWait(150);
        shot("agents-inside");
        click("agent-" + rename);  // 转到点击的那个，不是需要处理的那个
        QTRY_COMPARE(current(), first);
        QTRY_VERIFY(agent(rename)->panel()->active());
        QTest::qWait(100);
        QVERIFY(agent(rename)->panel()->active() && deep(rename) && !deep(test));
        workspace(shell)->select();
        QTRY_VERIFY(current() == shell && findView());
        click("name-" + first);  // 点击工作区时，转到需要处理的
        QTRY_VERIFY(current() == first && agent(test)->panel()->active());
        QTest::mouseClick(win_, Qt::RightButton, {}, middle("agent-" + test));
        QTRY_VERIFY(item("workspaceMenu")->isVisible());
        QCOMPARE(item("workspaceMenu")->property("items").toList().size(), 2);  // agent 的，不是工作区的
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(!item("workspaceMenu")->isVisible());
        workspaces_->closeNow(workspace(first));
        QTRY_COMPARE(current(), shell);
        write("settings.json", "{}");
        QTRY_VERIFY(item("noAgents"));
    }

    // layout 填写的图片：项目和 agent 前面各一张，agent 的随状态变化。没有填写时不占位置
    void pictures() {
        QVERIFY(QImageReader::supportedImageFormats().contains("webp"));  // 说明里写了可以用，而它是 Qt 单独的一个模块
        const QString shell = current();
        const QMap<QString, QString> colors = {{"home", "#aa3311"}, {"rest", "#33aa11"}, {"work", "#1133aa"}, {"wait", "#aa11aa"}};
        for (const auto& [name, color] : colors.asKeyValueRange())  // 宽是高的一半
            write("layouts/faces/" + name + ".svg", "<svg xmlns='http://www.w3.org/2000/svg' width='40' height='80'><rect width='40' height='80' fill='" + color + "'/></svg>");
        const QString people = "\"resting\": [\"rest.svg\"], \"working\": [\"work.svg\"], \"blocked\": [\"wait.svg\"], \"figureSize\": 60";
        const QString home = "\"projectPictures\": [\"home.svg\"], \"projectSize\": 50";
        const auto use = [&](const QString& lists, const QString& styles) {
            write("layouts/faces/layout.json", "{ \"title\": \"图片\", \"window\": { \"row\": [" + lists + ", { \"content\": true }] }, \"styles\": {" + styles + "} }");
            write("settings.json", "{ \"layout\": \"faces\" }");
        };
        const auto colorOf = [&](QQuickItem* i) { return screenshot().pixelColor(i->mapToScene(i->boundingRect().center()).toPoint()).name(); };
        const auto figure = [&](const QString& panel) { return item("agent-" + panel)->findChild<QQuickItem*>("agentFigure"); };
        const auto nameIn = [&](const QString& panel) { return item("agent-" + panel)->findChild<QQuickItem*>("agentName"); };

        run(named("甲", "state=idle:app=demo", "read x; ") + report("state=working:app=demo") + "read x; " + report("state=blocked:kind=permission:app=demo") + "cat");
        const QString first = current();
        QTRY_COMPARE(workspace(first)->agents().size(), 1);
        const QString panel = panelOf(workspace(first)->agents().constFirst());
        QTRY_VERIFY(item("agent-" + panel) && item("agent-" + panel)->isVisible());
        QTest::qWait(50);
        const double height = item("agent-" + panel)->height(), left = nameIn(panel)->x();
        QVERIFY(!figure(panel)->isVisible() && !item("projectPicture")->isVisible());

        QVERIFY(item("line-" + shell) && !item("line-" + shell)->isVisible());
        const double indent = item("name-" + shell)->x();
        use("{ \"column\": [{ \"function\": \"workspace.list\", \"input\": { \"agents\": false } }, { \"function\": \"agent.list\" }], \"size\": 250 }",
            "\"workspaces\": { \"options\": {" + home + "}, \"parts\": { \"line\": { \"border\": \"#22ccdd\", \"borderWidth\": 2 } } }, \"agents\": { \"options\": {" + people + "}, \"parts\": { \"row\": { \"spacing\": 9 } } }");
        QTRY_VERIFY(item("agent-" + panel) && figure(panel)->isVisible());
        QTRY_COMPARE(colorOf(figure(panel)), colors["rest"]);
        QCOMPARE(figure(panel)->size(), QSizeF(30, 60));
        QCOMPARE(nameIn(panel)->x(), left + 38);
        QCOMPARE(item("agent-" + panel)->height(), 68);
        QCOMPARE(item("agent-" + panel)->parentItem()->height(), 68 + 9 + 30);  // 还有标题，以及与下一项的距离
        QVERIFY(height < 68 && figure(panel)->property("paused").toBool());
        QTRY_COMPARE(colorOf(item("projectPicture")), colors["home"]);
        QCOMPARE(item("projectPicture")->size(), QSizeF(25, 50));

        // 连接线：从标题到第一个工作区，再到下一个，中间不断开
        workspaces_->create({{"command", "cat"}, {"folder", workspace(first)->folder()}});
        QTRY_VERIFY(current() != first && findView());
        const QString second = current();
        QTRY_VERIFY(item("line-" + second) && item("line-" + second)->isVisible());
        QTest::qWait(300);  // 移到位
        const auto lineOf = [&](const QString& w) { QQuickItem* i = item("line-" + w); return i->mapRectToScene(i->boundingRect()); };
        const QImage seen = screenshot();
        const auto drawn = [&](double x, double y) { return seen.pixelColor(int(x), int(y)).name(); };
        const bool below = lineOf(second).top() > lineOf(first).top();  // 两个都在同一个项目里，哪个在上面都可以
        const QRectF upper = lineOf(below ? first : second), lower = lineOf(below ? second : first);
        QCOMPARE(lower.top(), upper.bottom());
        for (double y = upper.top() + 1; y < lower.bottom() - 1; ++y) QCOMPARE(drawn(upper.x() + 1, y), QString("#22ccdd"));
        for (const QRectF& r : {upper, lower}) {
            QCOMPARE(drawn(r.right() - 1, r.bottom() - 1), QString("#22ccdd"));
            QVERIFY(drawn(r.right() - 1, r.bottom() - 6) != "#22ccdd");
        }
        QVERIFY(drawn(lower.x() + 1, lower.bottom() + 3) != "#22ccdd");  // 最后一个下面没有
        QVERIFY(item("name-" + first)->x() > indent && item("name-" + first)->mapToScene({}).x() > upper.right());
        shot("lines");
        workspaces_->closeNow(workspace(second));
        QTRY_VERIFY(!workspace(second));
        workspace(first)->select();
        QTRY_VERIFY(current() == first && findView());
        for (const char* state : {"work", "wait"}) {
            answer(panel, "\n");
            QTRY_COMPARE(colorOf(figure(panel)), colors[state]);
            QVERIFY(!figure(panel)->property("paused").toBool());
        }
        QTest::qWait(50);
        shot("pictures");
        workspace(shell)->select();
        QTRY_VERIFY(current() == shell && findView());
        QTest::qWait(150);
        QTest::mouseClick(win_, Qt::LeftButton, {}, figure(panel)->mapToScene({15, 30}).toPoint());  // 点图片也能转到它
        QTRY_COMPARE(current(), first);

        // 只有工作区列表时，画在工作区下面的 agent 前面
        use("{ \"function\": \"workspace.list\", \"size\": 250 }", "\"workspaces\": { \"options\": {" + home + ", " + people + "} }");
        QTRY_VERIFY(!item("noAgents"));
        QTRY_VERIFY(item("agent-" + panel) && figure(panel)->isVisible());
        QTRY_COMPARE(colorOf(figure(panel)), colors["wait"]);
        QTRY_COMPARE(colorOf(item("projectPicture")), colors["home"]);
        QCOMPARE(item("agent-" + panel)->height(), 68);
        QQuickItem* title = nullptr;  // 它上面的标题，工作区移到位以后不盖住其中的图片
        for (QQuickItem* i : items("projectPicture"))
            if (!title || i->mapToScene({}).y() > title->mapToScene({}).y()) title = i;
        QTRY_COMPARE(item("row-" + first)->mapToScene({}).y(), title->mapToScene({0, 50 + 4}).y());
        QTest::qWait(50);
        shot("pictures-inside");

        write("settings.json", "{}");
        QTRY_VERIFY(item("noAgents") && item("agent-" + panel));
        QTRY_COMPARE(item("agent-" + panel)->height(), height);
        QCOMPARE(nameIn(panel)->x(), left);
        QVERIFY(!item("line-" + shell)->isVisible());
        QCOMPARE(item("name-" + shell)->x(), indent);
        QVERIFY(!figure(panel)->isVisible() && !item("projectPicture")->isVisible());
        workspaces_->closeNow(workspace(first));
        QTRY_COMPARE(current(), shell);
    }

    // 左边拖得很窄时：文字不重叠，也不伸到面板外面
    void narrow() {
        const QString shell = current();
        for (const char* name : {"home", "rest"})
            write(QString("layouts/faces/%1.svg").arg(name), "<svg xmlns='http://www.w3.org/2000/svg' width='72' height='96'><rect width='72' height='96' fill='#33aa11'/></svg>");
        // 在项目的子目录里，并且起了名字，右边写明目录和分支
        const QString repo = QFileInfo(dir_.path()).canonicalFilePath() + "/narrow";
        QVERIFY(QDir().mkpath(repo + "/src"));
        write("../narrow/.git/HEAD", "ref: refs/heads/fix-login\n");
        run("cd '" + repo + "/src'; " + named("修改登录页面", "state=blocked:kind=permission:app=demo:msg=cm0gLXJmIGJ1aWxk", "") + hooks());
        const QString first = current();
        QTRY_COMPARE(workspace(first)->agents().size(), 1);
        const QString panel = panelOf(workspace(first)->agents().constFirst());
        answer(panel, "SessionStart claude-opus-5-6\n");
        QTRY_COMPARE(agent(panel)->model(), "Opus 5.6");
        answer(panel, "Stop claude-opus-5-6 medium\n");
        QTRY_COMPARE(agent(panel)->contextUsed(), 37904);
        workspace(first)->rename("登录");
        QTRY_VERIFY(workspace(first)->property("branch") == "fix-login" && workspace(first)->label() == "登录");
        const QString faces = "\"resting\": [\"rest.svg\"], \"figureSize\": 96", home = "\"projectPictures\": [\"home.svg\"], \"projectSize\": 64, \"branch\": true, \"branchIcon\": true";
        const QString both = "{ \"column\": [{ \"function\": \"workspace.list\", \"input\": { \"agents\": false } }, { \"function\": \"agent.list\" }], \"size\": %1 }";
        const QString one = "{ \"function\": \"workspace.list\", \"size\": %1 }";
        const QString styled = "\"workspaces\": { \"options\": {" + home + ", " + faces + "}, \"parts\": { \"line\": { \"border\": \"#22ccdd\" } } }, \"agents\": { \"options\": {" + faces + "} }";
        int n = 0;
        for (const QString& lists : {both, one})
            for (const QString& styles : {QString(), styled})
                for (const int width : {80, 110, 150, 200, 268}) {
                    write("layouts/faces/layout.json", QString("{ \"title\": \"窄 %1\", \"window\": { \"row\": [").arg(++n) + lists.arg(width) + ", { \"content\": true }] }, \"styles\": {" + styles + "} }");
                    write("settings.json", "{ \"layout\": \"faces\" }");
                    const QString where = QString("%1 %2 %3").arg(lists == both ? "两个列表" : "一个列表", styles.isEmpty() ? "没有图片" : "有图片").arg(width);
                    QTRY_VERIFY2(item("row-" + first) && qRound(item("row-" + first)->width()) == width && bool(item("noAgents")) == (lists == both)
                                 && item("agent-" + panel) && item("agent-" + panel)->isVisible()
                                 && item("agent-" + panel)->findChild<QQuickItem*>("agentFigure")->isVisible() == !styles.isEmpty(), qPrintable(where));
                    QTest::qWait(200);  // 移到位
                    struct Shown { QString name; QRectF rect; };
                    QList<Shown> all;
                    for (const char* name : {"cerdr", "create", "fold", "group", "projectPicture", "name-", "place-", "branch-", "actionName", "actionKeys", "agentGroup", "agentFigure", "agentName", "agentState", "agentPlace", "agentAbout"})
                        for (QQuickItem* i : QString(name).endsWith('-') ? QList<QQuickItem*>{item(name + shell), item(name + first)} : items(name)) {
                            const QVariant painted = i->property("contentWidth");
                            double w = painted.isValid() ? std::max(painted.toDouble(), 0.0) : i->width();
                            if (!i->isVisible() || w < 1 || (painted.isValid() && i->property("text").toString().isEmpty())) continue;
                            QRectF r = i->mapRectToScene(QRectF(0, 0, w, i->height()));
                            if (i->property("horizontalAlignment").toInt() == Qt::AlignRight) r.moveRight(i->mapToScene({i->width(), 0}).x());
                            all.append({name, r.adjusted(0.5, 3, -0.5, -3)});
                        }
                    QVERIFY(all.size() > 4);
                    for (qsizetype a = 0; a < all.size(); ++a) {
                        QVERIFY2(all[a].rect.left() >= 0 && all[a].rect.right() <= width, qPrintable(where + " 伸到外面：" + all[a].name));
                        for (qsizetype b = 0; b < a; ++b)
                            QVERIFY2(!all[a].rect.intersects(all[b].rect), qPrintable(where + " 重叠：" + all[a].name + " 和 " + all[b].name));
                    }
                    // 有 agent 列表时，等你处理的已经在它的最上面
                    QCOMPARE(item("nextWaiting")->isVisible(), lists == one);
                    if (width == 268) {
                        QCOMPARE(textOf(qPrintable("place-" + first)), styles.isEmpty() ? "src" : "src  ·  fix-login");
                        QCOMPARE(item("branch-" + first)->isVisible(), !styles.isEmpty());
                        QCOMPARE(item("row-" + first)->height() - (lists == one ? item("agent-" + panel)->height() : 0), 34.0);
                    }
                    // 图片下面有空的地方时，模型单独写一行，写得下思考强度
                    if (width == 268 && lists == both && !styles.isEmpty()) {
                        QCOMPARE(textOf("agentAbout"), "Opus 5.6 · medium · 38k");
                        QVERIFY(middle("agentAbout").y() > middle("agentPlace").y() + 10);
                        QCOMPARE(item("agent-" + panel)->height(), 104.0);
                    }
                    shot(qPrintable(QString("narrow-%1-%2-%3").arg(lists == both ? "two" : "one", styles.isEmpty() ? "plain" : "pictures").arg(width)));
                }
        write("settings.json", "{}");
        QTRY_VERIFY(item("noAgents"));
        workspaces_->closeNow(workspace(first));
        QTRY_COMPARE(current(), shell);
    }

    // 收起列表所在的一列。按钮在最上面一行的最右边，收起后在最上面，编号和圆点代替名字，说明、菜单和改名显示在旁边
    void fold() {
        const QString shell = current();
        const auto wide = [&] { return qRound(item("row-" + shell)->width()); };
        const auto shown = [&](const QString& name) { return item(name) && item(name)->isVisible(); };
        const auto away = [&] { QTest::mouseMove(win_, {700, 400}); };
        QTRY_VERIFY(findView() && shown("header") && shown("fold") && shown("create"));
        const int before = wide(), cells = view_->width();
        QCOMPARE(before, 250);
        run(named("改名", "state=blocked:kind=permission:app=demo:msg=cm0gLXJmIGJ1aWxk"));
        const QString second = current();
        QTRY_COMPARE(workspace(second)->agents().size(), 1);
        const QString panel = panelOf(workspace(second)->agents().constFirst());
        const QPoint button = middle("fold");
        QVERIFY2(button.x() == before - 24 && button.y() < 34, "最上面一行的最右边");
        QVERIFY(middle("cerdr").x() < 60 && middle("cerdr").y() == button.y());
        QCOMPARE(middle("create"), button - QPoint(32, 0));
        const QColor waiting = api()->theme()->waiting();

        const auto note = [&] {
            QStringList lines;
            for (const char* part : {"sideTitle", "sideDetail", "sideState"})
                for (QQuickItem* i : items(part))
                    if (i->isVisible() && !i->property("text").toString().isEmpty()) lines << i->property("text").toString();
            return lines.join("|");
        };
        const auto box = [&] {
            for (QQuickItem* i : items("sideNote"))
                if (i->isVisible()) return i->mapRectToScene(i->boundingRect());
            return QRectF();
        };

        // 展开时，说明在按钮下面
        for (const auto& [name, says] : {std::pair{"cerdr", "设置"}, std::pair{"create", "新建|Ctrl+Shift+N"}, std::pair{"fold", "收起|Ctrl+Shift+B"}}) {
            QTest::mouseMove(win_, middle(name));
            QTRY_COMPARE(note(), says);
            QVERIFY(box().top() > button.y() + 10 && box().left() >= 0 && box().right() <= before);
        }
        QTest::qWait(50);
        shot("fold-before");
        QTest::mouseClick(win_, Qt::LeftButton, {}, button);
        QTRY_COMPARE(wide(), 48);
        QTRY_COMPARE(middle("fold"), QPoint(24, button.y()));
        QTRY_COMPARE(qRound(view_->width()), cells + before - 48);
        QVERIFY(shown("create") && !shown("name-" + shell) && !shown("actionName") && !shown("group") && !shown("agentGroup") && !shown("agentName"));
        QCOMPARE(item("number-" + shell)->property("text").toString(), "1");
        QCOMPARE(item("number-" + second)->property("text").toString(), "2");
        QVERIFY(shown("projectLine") == (workspace(shell)->property("project") != workspace(second)->property("project")));
        QCOMPARE(dot(second), waiting);
        QQuickItem* mark = item("agent-" + panel)->findChild<QQuickItem*>("agentMark");
        QVERIFY(mark && mark->isVisible() && mark->property("color").value<QColor>() == waiting);
        QCOMPARE(item("agent-" + panel)->findChild<QQuickItem*>("agentNumber")->property("text").toString(), "2");

        // 鼠标放上去时，旁边写明是哪一个
        QCOMPARE(note(), "");
        away();
        QTest::qWait(50);
        QTest::mouseMove(win_, middle("fold"));
        QTRY_COMPARE(note(), "展开|Ctrl+Shift+B");
        QTest::mouseMove(win_, middle("cerdr"));
        QTRY_COMPARE(note(), "设置");
        QTest::mouseMove(win_, middle("create"));
        QTRY_COMPARE(note(), "新建|Ctrl+Shift+N");
        QTest::mouseMove(win_, middle("number-" + second));
        QTRY_COMPARE(note(), workspace(second)->label() + "|等你许可");  // 名字与项目的相同，只写一遍
        QTest::mouseMove(win_, middle("number-" + shell));
        QTRY_COMPARE(note(), workspace(shell)->label() + "|" + workspace(shell)->projectLabel());
        QTest::mouseMove(win_, middle("number-" + second));
        QTRY_VERIFY(note().contains("等你许可"));
        QVERIFY(box().left() >= 48 && box().right() < 400 && qAbs(box().center().y() - middle("number-" + second).y()) < 3);
        QTest::qWait(100);
        shot("fold-workspace");
        const QColor popup = api()->theme()->popup();
        QCOMPARE(screenshot().pixelColor(box().topLeft().toPoint() + QPoint(5, int(box().height() / 2))), popup);  // 没有被旁边的面板盖住
        QTest::mouseMove(win_, middle("agent-" + panel));
        QTRY_COMPARE(note(), "改名|" + workspace(second)->fullLabel() + "|等你许可  ·  rm -rf build");
        away();
        QTRY_COMPARE(note(), "");

        // 点击
        click("number-" + shell);
        QTRY_VERIFY(current() == shell && findView());
        QTRY_COMPARE(screenshot().pixelColor(4, middle("number-" + shell).y()), api()->theme()->selected());
        click("agent-" + panel);
        QTRY_VERIFY(current() == second && findView());

        // 菜单比这一列宽，完整地显示在旁边
        const auto menu = [&](const QString& name) {
            QTest::mouseClick(win_, Qt::RightButton, {}, middle(name));
            return QTest::qWaitFor([&] { return shown("menuItem") && note().isEmpty(); });
        };
        const auto choose = [&](const QString& text) {
            QTest::qWait(50);
            for (QQuickItem* i : items("menuItem"))
                if (i->isVisible() && i->property("modelData").toMap()["text"] == text) {
                    const QRectF r = i->mapRectToScene(i->boundingRect());
                    if (r.left() < 0 || r.right() > win_->width() || r.width() < i->implicitWidth()) return false;
                    QTest::mouseClick(win_, Qt::LeftButton, {}, r.center().toPoint());
                    return true;
                }
            return false;
        };
        const auto editor = [&] { return win_->activeFocusItem() && win_->activeFocusItem()->inherits("QQuickTextInput"); };
        QVERIFY(menu("number-" + second));
        QTest::qWait(100);
        QVERIFY2(shown("menuItem"), "菜单没有自己关上");
        shot("fold-menu");
        QVERIFY(choose("改名"));
        QTRY_VERIFY(editor());
        QTest::qWait(150);
        shot("fold-rename");
        QVERIFY(editor() && box().left() >= 48);
        for (const char c : {'n', 'e', 'w'}) QTest::keyClick(win_, c);
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_COMPARE(workspace(second)->label(), "new");
        QTRY_VERIFY(findView());
        QVERIFY(menu("agent-" + panel) && choose("改名"));
        QTRY_VERIFY(editor());
        QTest::keyClick(win_, 'x');
        QTest::keyClick(win_, Qt::Key_Escape);  // 取消
        QTRY_VERIFY(findView());
        QCOMPARE(agent(panel)->panel()->title(), "改名");
        QVERIFY(menu("agent-" + panel) && choose("改名"));
        QTRY_VERIFY(editor());
        QTest::keyClick(win_, 'y');
        QTest::keyClick(win_, Qt::Key_Return);
        QTRY_COMPARE(agent(panel)->panel()->title(), "y");
        QVERIFY(menu("number-" + shell));
        QTest::mouseClick(win_, Qt::LeftButton, {}, {700, 400});  // 点别处关闭
        QTRY_VERIFY(!shown("menuItem") && findView());

        // 其余两个按钮
        click("create");
        QTRY_VERIFY(shown("newWorkspace") && !findView());
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(findView());
        click("cerdr");
        QTRY_VERIFY(shown("settings") && !findView());
        QTest::keyClick(win_, Qt::Key_Escape);
        QTRY_VERIFY(findView());

        // 宽度固定，不能拖
        const int y = 400;
        QTest::mousePress(win_, Qt::LeftButton, {}, {48, y});
        for (int x = 50; x < 200; x += 25) QTest::mouseMove(win_, {x, y});
        QTest::mouseRelease(win_, Qt::LeftButton, {}, {200, y});
        QTest::qWait(100);
        QCOMPARE(wide(), 48);

        // 快捷键展开，正在改名也不影响；再按一次收起
        QVERIFY(menu("number-" + second) && choose("改名"));
        QTRY_VERIFY(editor());
        press("Ctrl+Shift+B");
        QTRY_COMPARE(wide(), before);
        QTRY_COMPARE(note(), "");
        QTRY_VERIFY(findView() && shown("name-" + second) && shown("agentName"));
        QCOMPARE(middle("fold"), button);
        QCOMPARE(middle("create"), button - QPoint(32, 0));
        press("Ctrl+Shift+B");
        QTRY_COMPARE(wide(), 48);

        // 列表在右边时，按钮在最右边，说明在左边。写了图片时显示图片
        write("layouts/faces/home.svg", "<svg xmlns='http://www.w3.org/2000/svg' width='72' height='96'><rect width='72' height='96' fill='#33aa11'/></svg>");
        write("layouts/faces/rest.svg", "<svg xmlns='http://www.w3.org/2000/svg' width='72' height='96'><rect width='72' height='96' fill='#aa3311'/></svg>");
        write("layouts/faces/layout.json", R"({ "title": "右边", "window": { "row": [{ "content": true }, { "function": "workspace.list", "size": 220 }] },
              "styles": { "workspaces": { "options": { "projectPictures": ["home.svg"], "resting": ["rest.svg"] } } } })");
        write("settings.json", R"({ "layout": "faces" })");
        QTRY_VERIFY(!item("noAgents") && shown("fold") && wide() == 48);
        QTRY_VERIFY(items("workspaceMenu").size() == 1 && items("agentMenu").isEmpty() && items("sideNote").size() == 1);  // 移到外面的也随面板一起删除
        QTRY_VERIFY(middle("fold").x() == win_->width() - 24);
        QTRY_VERIFY(shown("projectPicture") && shown("agentFigure"));
        const QPoint right = middle("fold");
        QTest::mouseMove(win_, middle("number-" + second));
        QTRY_VERIFY(!note().isEmpty() && box().right() <= win_->width() - 48 && box().left() > 600);
        QTest::qWait(150);
        shot("fold-right");
        QTest::mouseClick(win_, Qt::LeftButton, {}, right);
        QTRY_COMPARE(wide(), 220);
        QTRY_COMPARE(middle("fold"), right);
        QTRY_VERIFY(shown("name-" + second) && shown("create"));
        QTest::qWait(150);
        shot("fold-right-open");

        // 列表在上方时没有这个按钮，快捷键只提示
        write("layouts/faces/layout.json", R"({ "title": "上方", "window": { "column": [{ "function": "workspace.list", "size": 200 }, { "content": true }] } })");
        QTRY_VERIFY(wide() > 1000 && !shown("fold") && shown("cerdr") && shown("create"));
        QTRY_COMPARE(middle("create").x(), wide() - 24);  // 在收起的按钮的位置
        press("Ctrl+Shift+B");
        QTRY_VERIFY(problem().contains("不能收起"));
        write("settings.json", "{}");
        QTRY_VERIFY(item("noAgents") && wide() == before);
        workspaces_->closeNow(workspace(second));
        QTRY_COMPARE(current(), shell);
    }
};

CERDR_TEST_MAIN(AgentsTest)
#include "agents_test.moc"
