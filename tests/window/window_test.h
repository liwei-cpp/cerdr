// 窗口测试共用的部分：用真正的 server 和窗口界面测试。每个程序启动自己的 server，互不影响，可以同时运行。
// 设置 CERDR_SHOTS=<目录> 时保存截图。
#pragma once
#include <QDir>
#include <QImage>
#include <QPointer>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

#include "terminal_view.h"

// 接收网页中 JS 的结果
class Answer : public QObject {
    Q_OBJECT
public:
    QVariant value;
    bool got = false;
    Q_INVOKABLE void set(const QVariant& v) {
        value = v;
        got = true;
    }
};

// 剪贴板里是图片。files 不为空时是文件管理器里复制的文件，它们同时带有路径的文字
void copyImage(const QImage& image, const QString& text = {});
void copyFiles(const QStringList& files);

class WindowTest : public QObject {
    Q_OBJECT
protected:
    static constexpr auto kCtrlShift = Qt::ControlModifier | Qt::ShiftModifier;

    QTemporaryDir dir_;
    QSize size_{1200, 720};  // 打开时窗口的大小。不显示的窗口以后再改变大小，画面仍然是原来的
    std::unique_ptr<QQmlApplicationEngine> engine_;
    QStringList notices_;  // 出现过的提示，几秒以后就看不到了
    QQuickWindow* win_ = nullptr;
    QPointer<TerminalView> view_;  // 当前显示的终端，关闭后自动变为空
    Workspaces* workspaces_ = nullptr;

    // ---- 工作区，用编号表示 ----
    static QString idOf(const WorkspaceInfo* w) { return w ? w->id() : QString(); }
    static QStringList idsOf(const QList<WorkspaceInfo*>& list);
    QString current() const { return idOf(workspaces_->current()); }
    QStringList order() const { return idsOf(workspaces_->order()); }
    QStringList waiting() const { return idsOf(workspaces_->waiting()); }
    WorkspaceInfo* workspace(const QString& id) const;
    TerminalInfo* info(const QString& id) const;  // 工作区中的终端
    QStringList headings() const;                 // 列表中各组的标题，从上到下
    // agent 列表从上到下的内容：各组的标题，以及每个 agent 的名字和状态，例如“等你处理”“改名 等你许可”
    QStringList agentLines() const;
    QColor dot(const QString& id) const;  // 工作区列表中圆点的颜色，没有圆点时是透明的

    // ---- 窗口框架的提示 ----
    QString closing() const;       // 正在询问是否关闭的工作区
    QString closingPanel() const;  // 正在询问的面板
    // 询问的内容：标题，以及会丢失什么，每行一条
    QString question() const;
    void agree() { click("question-agree"); }
    void setClosing(WorkspaceInfo* w) { win_->setProperty("asking", QVariant::fromValue<QObject*>(w)); }
    QString problem() const { return win_->property("problem").toString(); }

    // ---- 界面中的元素，用 objectName 查找 ----
    QList<QQuickItem*> items(const QString& name, QQuickItem* from = nullptr) const;
    QQuickItem* item(const QString& name) const;  // 有几个时取看得见的
    static QList<QQuickItem*> allItems(QQuickItem* from);
    QString textOf(const char* name) const;
    QStringList untranslated() const;  // 看得见的文字中，还是中文的，以及显示不全的
    QPoint middle(const QString& name);
    // 标题栏中的元素。mod 是标题栏所属的面板显示的，在当前的工作区中
    QQuickItem* inBar(const QString& mod, const QString& name) const;
    void clickBar(const QString& mod, const QString& name);
    void click(const QString& name) { QTest::mouseClick(win_, Qt::LeftButton, {}, middle(name)); }
    QImage shot(const char* name);  // 返回保存的画面

    // ---- 打开窗口 ----
    void openWindow(bool safe = false);
    void checkPicture();
    QImage screenshot() const;  // 截取窗口，用它代替 grabWindow
    void openWindowAt(const QString& id);  // 打开后显示的工作区里没有终端
    void stopServer();  // 停止后台程序，窗口仍然开着

    // ---- 终端 ----
    bool findView();
    QString focused() const;  // 键盘在哪里，失败时用来查找原因  // 更新 view_，返回它是否拿到了键盘焦点
    void type(const QString& s);
    bool shows(const QString& s) const { return view_ && view_->plainText().contains(s); }
    bool underlined(TerminalView* v, int x, int y);  // 画面上这一格有没有下划线
    void clickLink(int x, int y);      // 等终端里的这一格显示为能点的，然后按住 Ctrl 点击
    void run(const QString& command);  // 在新的工作区中运行一条命令，模拟 agent
    static QString report(const char* fields);  // 报告 agent 状态的命令
    QString state() const;  // 失败时说明窗口和后台程序各自的情况

    // ---- 快捷键，写法与 Panel.shortcuts 的相同 ----
    void press(const QString& keys);
    QStringList offered() const;  // 当前的面板列出的，几个写在一起的分开

    // ---- 网页 ----
    // 在 WebPage（page 是它的 objectName）中执行，返回结果；还没有准备好时是一句说明
    QVariant askPage(const QString& page, const QString& code);

    // ---- 用户的文件和 mod ----
    QString config() const { return dir_.path() + "/config"; }
    void write(const QString& path, const QString& content) const;
    // 复制整个目录，例如示例 mod。目标在设置目录中
    void copyTree(const QString& from, const QString& to) const;
    void installMod(const QString& id, const QString& fields, const QString& qml) const;
    void openPanel(const QJsonObject& what);  // 在当前工作区中打开面板

private:
    bool silent_ = false;  // 网页上一次没有应答

private slots:
    void initTestCase();
    void cleanupTestCase();
};

// 与 QTEST_MAIN 相同，但使用与窗口程序一样的 Application
#define CERDR_TEST_MAIN(Test) \
    int main(int argc, char** argv) { \
        qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent"); /* 不能打开用户桌面上的文件管理器 */ \
        qputenv("CERDR_WINDOW_PROGRAM", "true"); /* 测试结束时还有调用在等，后台程序也不能另开一个窗口 */ \
        Application app(argc, argv); \
        app.setAttribute(Qt::AA_Use96Dpi, true); \
        Test test; \
        return QTest::qExec(&test, argc, argv); \
    }
