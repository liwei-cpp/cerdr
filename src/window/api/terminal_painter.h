// 把终端的内容画成场景图节点：字体、字形怎样放进格子、制表符、下划线和光标。
// 不处理输入，也不与 server 联系，那些在 TerminalView 中。
#pragma once
#include <QColor>
#include <QFont>
#include <QHash>
#include <QList>
#include <QPointF>
#include <QSizeF>
#include <QString>
#include <QVector>

class QQuickWindow;
class QSGNode;
class QSGTextNode;

class TerminalPainter {
public:
    struct Run {
        int x, cw;
        QList<uint> points;
        int fg, bg;
        quint32 attr;
    };
    struct Row {
        QVector<Run> runs;
        int selectFrom = -1, selectTo = -1;
        struct Range {
            int from, to;
            bool operator==(const Range&) const = default;
        };
        QVector<Range> links;  // 现在显示为能点的网址和路径，加下划线
        bool dirty = true;
    };
    struct Cursor {
        int x = 0, y = 0;
        bool inView = false, visible = false, blink = false;
        QString style;
        int color = -1;
    };
    struct Screen {
        QVector<Row> rows;
        Cursor cursor;
        int fg = 0xd4d4d4, bg = 0x1e1e1e;
        QColor selection;  // 选中的文字的底色
    };
    // 画面以外影响显示的内容
    struct View {
        QSizeF size;
        QString preedit;  // 输入法正在组的字
        QColor background;
        bool focused = false, cursorOn = true;
    };

    TerminalPainter();
    void setFont(const QString& family, qreal pointSize);
    void measure(qreal dpr);  // 字体或屏幕缩放改变后重新计算格子的大小
    const QFont& font() const { return font_; }
    qreal cellWidth() const { return cellW_; }
    qreal cellHeight() const { return cellH_; }
    qreal dpr() const { return dpr_; }

    void rebuild() { rebuild_ = true; }  // 下次重画全部的行
    // 只重画标为 dirty 的行，画完后清除标记
    QSGNode* paint(QSGNode* old, QQuickWindow* window, Screen& screen, const View& view);
    int built() const { return built_; }  // 最近一次重画的行数

private:
    static bool blankAt(const Row& row, int x);
    void buildRow(QSGNode* node, const Row& row);
    void addText(QSGTextNode* node, const QString& text, QPointF at, int cells, const QFont& font,
                 const QColor& color);
    bool drawBox(QSGNode* node, uint c, qreal x, const QColor& color);
    void buildCursor(QSGNode* node, const Screen& screen, const View& view);
    qreal advance(uint c, bool bold);
    const QFont& fontFor(bool bold, bool italic, qreal gap);
    // 比格子宽的字形怎样放进格子
    struct Fit {
        QFont font;
        QPointF offset;
    };
    const Fit& fitFor(const QString& text, qreal room, bool bold, bool italic);
    QColor blend(QRgb a, QRgb b, qreal t) const;

    QFont font_;
    qreal cellW_ = 8, cellH_ = 16, baseline_ = 12, line_ = 1, dpr_ = 1;
    QHash<quint64, qreal> advances_;
    QHash<quint64, QFont> fonts_;
    QHash<QString, Fit> fits_;
    QQuickWindow* window_ = nullptr;  // 以下四项只在 paint 期间有效
    int fg_ = 0, bg_ = 0;
    QColor selection_;
    bool rebuild_ = true;
    int built_ = 0;
};
