// 显示一个终端，并把键盘、输入法和鼠标操作发给 server。
// 自己不解析终端内容，只显示 server 发来的行，由 TerminalPainter 绘制。看不见时不接收画面，保留最后的内容。
#pragma once
#include <QColor>
#include <QGuiApplication>
#include <QJsonObject>
#include <QPointer>
#include <QQuickItem>
#include <QTimer>
#include <QtQml/qqmlregistration.h>
#include <optional>

#include "cerdr_api.h"
#include "links.h"
#include "terminal_painter.h"

class TerminalView : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString term READ term WRITE setTerm NOTIFY termChanged)
    // 能容纳的尺寸，用于 Cerdr.terminals.newSize
    Q_PROPERTY(QVariantMap size READ sizeParams NOTIFY gridChanged)
    // 终端的底色，随主题透明；程序换成别的颜色时不透明
    Q_PROPERTY(QColor background READ background NOTIFY backgroundChanged)
    // 自己画底色。面板已经用 background 画了时设为 false，否则透明的底色会叠两层
    Q_PROPERTY(bool filled MEMBER filled_ WRITE setFilled NOTIFY filledChanged)
    // 历史输出的位置，0 到 1；position + size == 1 表示在底部
    Q_PROPERTY(qreal scrollPosition READ scrollPosition NOTIFY scrollChanged)
    Q_PROPERTY(qreal scrollSize READ scrollSize NOTIFY scrollChanged)
public:
    // 现在按着哪些修饰键。默认问显示器，测试换成 Qt 记录的：模拟的按键显示器不知道
    static inline Qt::KeyboardModifiers (*heldModifiers)() = &QGuiApplication::queryKeyboardModifiers;

    explicit TerminalView(QQuickItem* parent = nullptr);

    ServerLink* link() const { return link_; }
    QString term() const { return term_; }
    void setTerm(const QString& t);
    int columns() const { return cols_; }
    int rows() const { return rows_; }
    QColor background() const;
    void setFilled(bool on);
    qreal scrollPosition() const { return total_ > 0 ? qreal(offset_) / total_ : 0; }
    qreal scrollSize() const { return total_ > 0 ? qreal(shown_) / total_ : 1; }

    Q_INVOKABLE void copy();
    Q_INVOKABLE void scrollTo(qreal position);  // 与 scrollPosition 的含义相同
    Q_INVOKABLE void paste();
    QVariantMap sizeParams() const;

    // 测试用：最近一次更新画面所用的毫秒数和重建的行数
    double lastPaintMs() const { return lastPaintMs_; }
    int lastPaintRows() const { return lastPaintRows_; }
    int paintCount() const { return paintCount_; }  // 重新生成过文字的次数
    QString plainText() const;
    QRectF cellRect(int x, int y, int cells = 1) const;

signals:
    // 用户按住 Ctrl 点击了网址或文件路径。on 和 values 可以直接交给 Cerdr.trigger
    void linkActivated(const QString& on, const QVariantMap& values);
    void termChanged();
    void gridChanged();
    void backgroundChanged();
    void filledChanged();
    void scrollChanged();

protected:
    void componentComplete() override;
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;
    void geometryChange(const QRectF& now, const QRectF& before) override;
    void itemChange(ItemChange change, const ItemChangeData& data) override;
    void keyPressEvent(QKeyEvent* e) override;
    void keyReleaseEvent(QKeyEvent* e) override;
    void inputMethodEvent(QInputMethodEvent* e) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery q) const override;
    void focusInEvent(QFocusEvent* e) override;
    void focusOutEvent(QFocusEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void hoverEnterEvent(QHoverEvent* e) override;
    void hoverMoveEvent(QHoverEvent* e) override;
    void hoverLeaveEvent(QHoverEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;

private:
    using Run = TerminalPainter::Run;
    using Row = TerminalPainter::Row;
    using Cursor = TerminalPainter::Cursor;

    void onMessage(const QJsonObject& m);
    void applyFont();
    void applyColors();
    void zoom(int step);
    void applyScreen(const QJsonObject& m);
    void sendTerm(const char* type, QJsonObject m = {});
    void sendKey(QKeyEvent* e, bool release);
    void sendMouse(const char* action, int button, QPointF pos, Qt::KeyboardModifiers mods);
    void updateMetrics();
    void updateGrid();
    void attach();
    void detach();
    bool leave();
    void restartBlink();
    void extendSelection(QPointF pos);
    QPoint cellAt(QPointF pos) const;
    QString rowText(int y, QVector<int>* columns) const;
    // 长的网址会折成几行，这里是连在一起的几行
    struct Cell {
        int y, from, to;
    };
    struct Line {
        QString text;
        QVector<Cell> cells;  // 每个字符所在的格子
        int last = 0;         // 最后一行
    };
    Line lineAt(int y) const;
    QVector<Link> linksIn(const Line& line) const;  // 只包括现在有办法打开的
    Link linkAt(QPoint cell, Line* line = nullptr) const;
    void showLinks(bool ctrl);
    void showLinks();
    void showAllLinks(bool on);
    void pasteText(const QString& text);

    QPointer<ServerLink> link_;
    QPointer<Terminals> terminals_;
    QPointer<Theme> theme_;
    QString term_, attached_;
    QString linkCwd_;  // 终端所在的目录，变了就重新计算链接
    TerminalPainter painter_;
    TerminalPainter::Screen screen_;
    int cols_ = 0, rows_ = 0;
    qint64 total_ = 0, offset_ = 0, shown_ = 0;
    bool mouseMode_ = false;
    QString preedit_;

    QTimer blink_, autoScroll_, resize_;
    bool blinkOn_ = true;
    int clicks_ = 0;
    qint64 lastClick_ = 0;
    QPoint lastCell_{-1, -1};
    QPointF dragPos_;
    bool selecting_ = false, dragged_ = false;
    int reportedButton_ = 0;
    std::optional<QPointF> hover_;  // 鼠标的位置，不在这里时为空
    QPointer<QQuickWindow> watched_;  // 从它得知按下和松开 Ctrl
    QTimer ctrlHeld_;
    bool allLinks_ = false;  // 单独按住 Ctrl 时，显示全部能点的
    qreal wheelRest_ = 0;
    double lastPaintMs_ = 0;
    int lastPaintRows_ = 0, paintCount_ = 0;
    bool filled_ = true;
};
