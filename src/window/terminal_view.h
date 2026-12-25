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

#include "server_link.h"

class QSGTextNode;

class TerminalView : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(ServerLink* link READ link WRITE setLink NOTIFY linkChanged)
    Q_PROPERTY(QString term READ term WRITE setTerm NOTIFY termChanged)
    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY fontChanged)
    Q_PROPERTY(qreal fontSize READ fontSize WRITE setFontSize NOTIFY fontChanged)
    Q_PROPERTY(int columns READ columns NOTIFY gridChanged)
    Q_PROPERTY(int rows READ rows NOTIFY gridChanged)
    Q_PROPERTY(QColor background READ background NOTIFY backgroundChanged)
    // 历史输出的位置，0 到 1；position + size == 1 表示在底部
    Q_PROPERTY(qreal scrollPosition READ scrollPosition NOTIFY scrollChanged)
    Q_PROPERTY(qreal scrollSize READ scrollSize NOTIFY scrollChanged)
public:
    explicit TerminalView(QQuickItem* parent = nullptr);

    ServerLink* link() const { return link_; }
    void setLink(ServerLink* l);
    QString term() const { return term_; }
    void setTerm(const QString& t);
    QString fontFamily() const { return font_.family(); }
    void setFontFamily(const QString& f);
    qreal fontSize() const { return font_.pointSizeF(); }
    void setFontSize(qreal s);
    int columns() const { return cols_; }
    int rows() const { return rows_; }
    QColor background() const { return QColor::fromRgb(QRgb(bg_)); }
    qreal scrollPosition() const { return total_ > 0 ? qreal(offset_) / total_ : 0; }
    qreal scrollSize() const { return total_ > 0 ? qreal(shown_) / total_ : 1; }

    Q_INVOKABLE void copy();
    Q_INVOKABLE void paste();
    // 新建终端时使用的尺寸，与接上时一致，避免程序启动后马上重排
    Q_INVOKABLE QVariantMap sizeParams() const;

    // 测试用：最近一次更新画面所用的毫秒数和重建的行数
    double lastPaintMs() const { return lastPaintMs_; }
    int lastPaintRows() const { return lastPaintRows_; }
    QString plainText() const;
    QRectF cellRect(int x, int y, int cells = 1) const;

signals:
    void linkChanged();
    void termChanged();
    void fontChanged();
    void gridChanged();
    void backgroundChanged();
    void scrollChanged();

protected:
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
    void pasteText(const QString& text);

    void buildRow(QSGNode* node, const Row& row);
    void addText(QSGTextNode* node, const QString& text, int x, int cells, const QFont& font,
                 const QColor& color);
    bool drawBox(QSGNode* node, uint c, qreal x, const QColor& color);
    void buildCursor(QSGNode* node);
    qreal advance(uint c, bool bold);
    const QFont& fontFor(bool bold, bool italic, qreal gap);
    QColor blend(QRgb a, QRgb b, qreal t) const;

    QPointer<ServerLink> link_;
    QString term_, attached_;
    QFont font_;
    qreal cellW_ = 8, cellH_ = 16, baseline_ = 12, line_ = 1, dpr_ = 1;
    int cols_ = 0, rows_ = 0;
    QHash<quint64, qreal> advances_;
    QHash<quint64, QFont> fonts_;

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
    int lastPaintRows_ = 0;
};
