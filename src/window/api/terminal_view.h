// 显示一个终端，并把键盘、输入法和鼠标操作发给 server。
// 自己不解析终端内容，只画 server 发来的行。看不见时不接收画面，保留最后的内容。
#pragma once
#include <QColor>
#include <QFont>
#include <QHash>
#include <QJsonObject>
#include <QPointer>
#include <QQuickItem>
#include <QTimer>
#include <QVector>
#include <QtQml/qqmlregistration.h>

#include "cerdr_api.h"
#include "links.h"

class QSGTextNode;

class TerminalView : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString term READ term WRITE setTerm NOTIFY termChanged)
    // 能容纳的尺寸，用于 Cerdr.terminals.newSize
    Q_PROPERTY(QVariantMap size READ sizeParams NOTIFY gridChanged)
    Q_PROPERTY(QColor background READ background NOTIFY backgroundChanged)
    // 历史输出的位置，0 到 1；position + size == 1 表示在底部
    Q_PROPERTY(qreal scrollPosition READ scrollPosition NOTIFY scrollChanged)
    Q_PROPERTY(qreal scrollSize READ scrollSize NOTIFY scrollChanged)
public:
    explicit TerminalView(QQuickItem* parent = nullptr);

    ServerLink* link() const { return link_; }
    QString term() const { return term_; }
    void setTerm(const QString& t);
    int columns() const { return cols_; }
    int rows() const { return rows_; }
    QColor background() const { return QColor::fromRgb(QRgb(bg_)); }
    qreal scrollPosition() const { return total_ > 0 ? qreal(offset_) / total_ : 0; }
    qreal scrollSize() const { return total_ > 0 ? qreal(shown_) / total_ : 1; }

    Q_INVOKABLE void copy();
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
    void hoverMoveEvent(QHoverEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;

private:
    struct Run {
        int x, cw;
        QList<uint> points;
        int fg, bg;
        quint32 attr;
    };
    struct Row {
        QVector<Run> runs;
        int selectFrom = -1, selectTo = -1;
        bool dirty = true;
    };
    struct Cursor {
        int x = 0, y = 0;
        bool inView = false, visible = false, blink = false;
        QString style;
        int color = -1;
    };

    void onMessage(const QJsonObject& m);
    void applyFont();
    void zoom(int step);
    void applyScreen(const QJsonObject& m);
    void sendTerm(const char* type, QJsonObject m = {});
    void sendKey(QKeyEvent* e, bool release);
    void sendMouse(const char* action, int button, QPointF pos, Qt::KeyboardModifiers mods);
    void updateMetrics();
    void updateGrid();
    void attach();
    void detach();
    void restartBlink();
    void extendSelection(QPointF pos);
    QPoint cellAt(QPointF pos) const;
    QString rowText(int y, QVector<int>* columns) const;
    Link linkAt(QPoint cell) const;
    void pasteText(const QString& text);

    static bool blankAt(const Row& row, int x);
    void buildRow(QSGNode* node, const Row& row);
    void addText(QSGTextNode* node, const QString& text, QPointF at, int cells, const QFont& font,
                 const QColor& color);
    bool drawBox(QSGNode* node, uint c, qreal x, const QColor& color);
    void buildCursor(QSGNode* node);
    qreal advance(uint c, bool bold);
    const QFont& fontFor(bool bold, bool italic, qreal gap);
    // 比格子宽的字形怎样放进格子
    struct Fit {
        QFont font;
        QPointF offset;
    };
    const Fit& fitFor(const QString& text, qreal room, bool bold, bool italic);
    QColor blend(QRgb a, QRgb b, qreal t) const;

    QPointer<ServerLink> link_;
    QPointer<Theme> theme_;
    QString term_, attached_;
    QFont font_;
    qreal cellW_ = 8, cellH_ = 16, baseline_ = 12, line_ = 1, dpr_ = 1;
    int cols_ = 0, rows_ = 0;
    QHash<quint64, qreal> advances_;
    QHash<quint64, QFont> fonts_;
    QHash<QString, Fit> fits_;

    QVector<Row> lines_;
    Cursor cursor_;
    int fg_ = 0xd4d4d4, bg_ = 0x1e1e1e;
    qint64 total_ = 0, offset_ = 0, shown_ = 0;
    bool mouseMode_ = false, rebuild_ = true;
    QString preedit_;

    QTimer blink_, autoScroll_, resize_;
    bool blinkOn_ = true;
    int clicks_ = 0;
    qint64 lastClick_ = 0;
    QPoint lastCell_{-1, -1};
    QPointF dragPos_;
    bool selecting_ = false, dragged_ = false;
    int reportedButton_ = 0;
    qreal wheelRest_ = 0;
    double lastPaintMs_ = 0;
    int lastPaintRows_ = 0, paintCount_ = 0;
};
