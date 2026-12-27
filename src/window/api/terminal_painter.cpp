#include "terminal_painter.h"

#include <QFontMetricsF>
#include <QMatrix4x4>
#include <QQuickWindow>
#include <QSGSimpleRectNode>
#include <QSGTextNode>
#include <QTextLayout>
#include <cmath>

#include "common/protocol.h"

using Attr = cerdr::protocol::Attr;

namespace {

constexpr int kSelection = 0x3a5a8c;

void addRect(QSGNode* parent, qreal x, qreal y, qreal w, qreal h, const QColor& c) {
    if (w > 0 && h > 0) parent->appendChildNode(new QSGSimpleRectNode(QRectF(x, y, w, h), c));
}

// 只用来容纳其它节点的节点。不能用普通的 QSGNode：
// 它已经显示之后再加入的内容会丢失位置，画到窗口左上角（Qt 6.12.1）
QSGNode* newGroup() { return new QSGTransformNode; }

struct RootNode : QSGNode {
    QSGSimpleRectNode* back = nullptr;
    QSGNode* rows = nullptr;
    QSGNode* cursor = nullptr;
};

void clearNode(QSGNode* n) {
    while (QSGNode* c = n->firstChild()) {
        n->removeChildNode(c);
        delete c;
    }
}

}  // namespace

TerminalPainter::TerminalPainter() {
    font_.setStyleHint(QFont::Monospace);
    font_.setKerning(false);
}

void TerminalPainter::setFont(const QString& family, qreal pointSize) {
    font_.setFamily(family);
    font_.setPointSizeF(pointSize);
}

// 格子的宽高取整到物理像素，文字才能清晰并且左右对齐
void TerminalPainter::measure(qreal dpr) {
    dpr_ = dpr;
    font_.setLetterSpacing(QFont::AbsoluteSpacing, 0);
    const QFontMetricsF fm(font_);
    const auto snap = [this](qreal v) { return std::max(1.0, std::round(v * dpr_)) / dpr_; };
    cellW_ = snap(fm.horizontalAdvance(QLatin1Char('M')));
    cellH_ = snap(fm.height());
    baseline_ = snap(fm.ascent());
    line_ = snap(std::max(1.0, fm.lineWidth()));
    advances_.clear();
    fonts_.clear();
    fits_.clear();
    rebuild_ = true;
}

QColor TerminalPainter::blend(QRgb a, QRgb b, qreal t) const {
    const auto mix = [t](int x, int y) { return int(x * (1 - t) + y * t); };
    return QColor(mix(qRed(a), qRed(b)), mix(qGreen(a), qGreen(b)), mix(qBlue(a), qBlue(b)));
}

// 字符的自然宽度。中文等字符在回退字体中宽度往往不是两格，需要补足
qreal TerminalPainter::advance(uint c, bool bold) {
    // 常用汉字宽度一致，共用一项
    const uint key = c >= 0x4e00 && c <= 0x9fff ? 0x4e00 : c;
    const quint64 k = quint64(key) << 1 | (bold ? 1 : 0);
    if (const auto it = advances_.constFind(k); it != advances_.constEnd()) return *it;
    const char32_t ch = c;
    const qreal w = QFontMetricsF(fontFor(bold, false, 0)).horizontalAdvance(QString::fromUcs4(&ch, 1));
    advances_.insert(k, w);
    return w;
}

// 字体对象第一次使用时要查找字体文件和回退字体，因此保留下来重复使用
const QFont& TerminalPainter::fontFor(bool bold, bool italic, qreal gap) {
    const quint64 k = quint64(qint32(std::lround(gap * 1000))) << 2 | (bold ? 1 : 0) | (italic ? 2 : 0);
    const auto it = fonts_.constFind(k);
    if (it != fonts_.constEnd()) return *it;
    QFont f = font_;
    // 不用 Bold：对可变字体，Qt 选用真正的粗体之后还会再描粗一遍，笔画多的汉字会糊成一团
    if (bold) f.setWeight(QFont::DemiBold);
    f.setItalic(italic);
    f.setLetterSpacing(QFont::AbsoluteSpacing, gap);
    return *fonts_.insert(k, f);
}

// 引号、圆点、省略号等在中文字体里有两格宽，而程序只留了一格。只看有墨迹的部分：
// 放得下时移进 room 的宽度里，放不下时缩小，并保持原来的高低位置
const TerminalPainter::Fit& TerminalPainter::fitFor(const QString& text, qreal room, bool bold, bool italic) {
    const QString key = QChar(int(room * 2 / cellW_) << 2 | (bold ? 1 : 0) | (italic ? 2 : 0)) + text;
    if (const auto it = fits_.constFind(key); it != fits_.constEnd()) return *it;
    Fit fit{fontFor(bold, italic, 0), {}};
    const QRectF natural = QFontMetricsF(fit.font).tightBoundingRect(text);
    QRectF ink = natural;
    if (ink.width() > room) {
        fit.font.setPointSizeF(fit.font.pointSizeF() * room / ink.width());
        ink = QFontMetricsF(fit.font).tightBoundingRect(text);
    }
    const auto snap = [this](qreal v) { return std::round(v * dpr_) / dpr_; };
    const qreal left = std::max(0.0, std::min(ink.left(), room - ink.width()));
    fit.offset = {snap(left - ink.left()), snap(natural.center().y() - ink.center().y())};
    return *fits_.insert(key, fit);
}

void TerminalPainter::addText(QSGTextNode* node, const QString& text, QPointF at, int cells,
                           const QFont& font, const QColor& color) {
    QTextLayout layout(text, font);
    QTextOption option;
    option.setWrapMode(QTextOption::NoWrap);
    layout.setTextOption(option);
    layout.beginLayout();
    QTextLine line = layout.createLine();
    line.setLineWidth(cells * cellW_ * 4 + 100);
    layout.endLayout();
    // 颜色在加入时确定，之后再改不影响已加入的文字。比用排版格式设置颜色快得多
    node->setColor(color);
    // 回退字体的高度可能不同，以基线对齐
    node->addTextLayout(at + QPointF(0, baseline_ - line.ascent()), &layout);
}

// 制表符和方块自己画：字体里的字形往往接不上，会出现断线
bool TerminalPainter::drawBox(QSGNode* node, uint c, qreal x, const QColor& color) {
    if (c < 0x2500 || c > 0x259f) return false;
    const qreal w = cellW_, h = cellH_, t = line_;
    const auto snap = [this](qreal v) { return std::round(v * dpr_) / dpr_; };
    const qreal cx = snap((w - t) / 2), cy = snap((h - t) / 2);

    if (c >= 0x2580) {
        if (c >= 0x2591 && c <= 0x2593) {  // 灰度
            QColor shade = color;
            shade.setAlphaF((c - 0x2590) * 0.25f);
            addRect(node, x, 0, w, h, shade);
            return true;
        }
        if (c == 0x2580) return addRect(node, x, 0, w, snap(h / 2), color), true;
        if (c <= 0x2588) {
            const qreal top = snap(h - h * (c - 0x2580) / 8);
            return addRect(node, x, top, w, h - top, color), true;
        }
        if (c <= 0x258f) return addRect(node, x, 0, snap(w * (0x2590 - c) / 8), h, color), true;
        const qreal mx = snap(w / 2), my = snap(h / 2);
        if (c == 0x2590) return addRect(node, x + mx, 0, w - mx, h, color), true;
        if (c == 0x2594) return addRect(node, x, 0, w, snap(h / 8), color), true;
        if (c == 0x2595) {
            const qreal b = snap(w / 8);
            return addRect(node, x + w - b, 0, b, h, color), true;
        }
        // 四分块：左上 1，右上 2，左下 4，右下 8
        static constexpr int quads[] = {4, 8, 1, 13, 9, 7, 11, 2, 6, 14};
        const int q = quads[c - 0x2596];
        if (q & 1) addRect(node, x, 0, mx, my, color);
        if (q & 2) addRect(node, x + mx, 0, w - mx, my, color);
        if (q & 4) addRect(node, x, my, mx, h - my, color);
        if (q & 8) addRect(node, x + mx, my, w - mx, h - my, color);
        return true;
    }

    if (c >= 0x256d && c <= 0x2570) {  // 圆角 ╭ ╮ ╯ ╰
        const bool right = c == 0x256d || c == 0x2570, down = c == 0x256d || c == 0x256e;
        const qreal r = std::min(w, h) / 2;
        // 圆弧之外的直线部分
        if (down)
            addRect(node, x + cx, cy + r, t, h - cy - r, color);
        else
            addRect(node, x + cx, 0, t, cy + t - r, color);
        if (right)
            addRect(node, x + cx + r, cy, w - cx - r, t, color);
        else
            addRect(node, x, cy, cx + t - r, t, color);
        const int steps = std::max(4, int(r * dpr_ * 1.6));
        const qreal ox = right ? cx + r : cx + t - r - t, oy = down ? cy + r : cy + t - r - t;
        for (int i = 0; i <= steps; ++i) {
            const qreal a = M_PI / 2 * i / steps;
            addRect(node, x + snap(ox + (right ? -1 : 1) * r * std::cos(a)),
                    snap(oy + (down ? -1 : 1) * r * std::sin(a)), t, t, color);
        }
        return true;
    }

    // 直线：左、右、上、下各为 0 无，1 细，2 粗，3 双线
    struct Arms { quint8 l, r, u, d; };
    static const QHash<uint, Arms> arms{
        {0x2500, {1, 1, 0, 0}}, {0x2501, {2, 2, 0, 0}}, {0x2502, {0, 0, 1, 1}}, {0x2503, {0, 0, 2, 2}},
        {0x250c, {0, 1, 0, 1}}, {0x250f, {0, 2, 0, 2}}, {0x2510, {1, 0, 0, 1}}, {0x2513, {2, 0, 0, 2}},
        {0x2514, {0, 1, 1, 0}}, {0x2517, {0, 2, 2, 0}}, {0x2518, {1, 0, 1, 0}}, {0x251b, {2, 0, 2, 0}},
        {0x251c, {0, 1, 1, 1}}, {0x2523, {0, 2, 2, 2}}, {0x2524, {1, 0, 1, 1}}, {0x252b, {2, 0, 2, 2}},
        {0x252c, {1, 1, 0, 1}}, {0x2533, {2, 2, 0, 2}}, {0x2534, {1, 1, 1, 0}}, {0x253b, {2, 2, 2, 0}},
        {0x253c, {1, 1, 1, 1}}, {0x254b, {2, 2, 2, 2}}, {0x2550, {3, 3, 0, 0}}, {0x2551, {0, 0, 3, 3}},
        {0x2554, {0, 3, 0, 3}}, {0x2557, {3, 0, 0, 3}}, {0x255a, {0, 3, 3, 0}}, {0x255d, {3, 0, 3, 0}},
        {0x2560, {0, 3, 3, 3}}, {0x2563, {3, 0, 3, 3}}, {0x2566, {3, 3, 0, 3}}, {0x2569, {3, 3, 3, 0}},
        {0x256c, {3, 3, 3, 3}}, {0x2574, {1, 0, 0, 0}}, {0x2575, {0, 0, 1, 0}}, {0x2576, {0, 1, 0, 0}},
        {0x2577, {0, 0, 0, 1}}, {0x2578, {2, 0, 0, 0}}, {0x2579, {0, 0, 2, 0}}, {0x257a, {0, 2, 0, 0}},
        {0x257b, {0, 0, 0, 2}}};
    const auto it = arms.constFind(c);
    if (it == arms.constEnd()) return false;  // 虚线、混合线等交给字体
    const auto horizontal = [&](int kind, qreal from, qreal to) {
        if (kind == 3) {
            addRect(node, x + from, cy - t, to - from, t, color);
            addRect(node, x + from, cy + t, to - from, t, color);
        } else if (kind) {
            const qreal k = kind == 2 ? t * 2 : t;
            addRect(node, x + from, kind == 2 ? snap(cy - t / 2) : cy, to - from, k, color);
        }
    };
    const auto vertical = [&](int kind, qreal from, qreal to) {
        if (kind == 3) {
            addRect(node, x + cx - t, from, t, to - from, color);
            addRect(node, x + cx + t, from, t, to - from, color);
        } else if (kind) {
            const qreal k = kind == 2 ? t * 2 : t;
            addRect(node, x + (kind == 2 ? snap(cx - t / 2) : cx), from, k, to - from, color);
        }
    };
    const Arms& a = *it;
    const qreal pad = (a.l | a.r | a.u | a.d) == 3 ? t : 0;  // 双线的转角要伸到外侧
    horizontal(a.l, 0, cx + t + pad);
    horizontal(a.r, cx - pad, w);
    vertical(a.u, 0, cy + t + pad);
    vertical(a.d, cy - pad, h);
    return true;
}

bool TerminalPainter::blankAt(const Row& row, int x) {
    for (const Run& r : row.runs) {
        const bool cluster = r.attr & Attr::Cluster;
        const int n = cluster ? 1 : int(r.points.size());
        if (x >= r.x && x < r.x + n * r.cw) return !cluster && r.points[(x - r.x) / r.cw] == ' ';
    }
    return true;
}

void TerminalPainter::buildRow(QSGNode* node, const Row& row) {
    QSGNode* back = newGroup();
    QSGNode* front = newGroup();
    QSGTextNode* text = window_->createTextNode();
    // 原生绘制更清晰，但只适合整数倍缩放
    text->setRenderType(qFuzzyCompare(dpr_, std::round(dpr_)) ? QSGTextNode::NativeRendering
                                                              : QSGTextNode::QtRendering);
    node->appendChildNode(back);
    const qreal under = std::min(baseline_ + line_ * 2, cellH_ - line_);  // 下划线的位置

    // 后面是空格时可以多用半格，否则带圈的数字、箭头和图标会小得看不清
    const auto roomAt = [&](int x, int cells) { return (cells + (blankAt(row, x + cells) ? 0.5 : 0)) * cellW_; };
    for (const Run& r : row.runs) {
        const bool cluster = r.attr & Attr::Cluster;
        const int count = cluster ? 1 : int(r.points.size());
        const int cells = count * r.cw;
        QRgb fg = QRgb(r.fg < 0 ? fg_ : r.fg), bg = QRgb(r.bg < 0 ? bg_ : r.bg);
        bool filled = r.bg >= 0;
        if (r.attr & Attr::Inverse) {
            std::swap(fg, bg);
            filled = true;
        }
        if (filled) addRect(back, r.x * cellW_, 0, cells * cellW_, cellH_, QColor::fromRgb(bg));
        if (r.attr & Attr::Invisible) continue;
        const QColor color = r.attr & Attr::Faint ? blend(fg, bg, 0.45) : QColor::fromRgb(fg);

        const bool bold = r.attr & Attr::Bold, italic = r.attr & Attr::Italic;
        if (cluster) {
            const QString all = QString::fromUcs4(reinterpret_cast<const char32_t*>(r.points.data()), r.points.size());
            const Fit& fit = fitFor(all, roomAt(r.x, r.cw), bold, italic);
            addText(text, all, fit.offset + QPointF(r.x * cellW_, 0), r.cw, fit.font, color);
        } else {
            // 自然宽度相同的相邻字符一起排版，用字间距补到整格
            QString part;
            int partX = 0, partCells = 0;
            qreal partGap = 0;
            const auto flush = [&] {
                if (part.trimmed().isEmpty()) return part.clear();
                addText(text, part, {partX * cellW_, 0}, partCells, fontFor(bold, italic, partGap), color);
                part.clear();
            };
            for (int i = 0; i < count; ++i) {
                const uint c = r.points[i];
                const int x = r.x + i * r.cw;
                if (drawBox(front, c, x * cellW_, color)) {
                    flush();
                    continue;
                }
                const qreal gap = r.cw * cellW_ - advance(c, bold);
                if (gap < -0.1 * cellW_) {
                    flush();
                    const char32_t wide = c;
                    const QString one = QString::fromUcs4(&wide, 1);
                    const Fit& fit = fitFor(one, roomAt(x, r.cw), bold, italic);
                    addText(text, one, fit.offset + QPointF(x * cellW_, 0), r.cw, fit.font, color);
                    continue;
                }
                if (!part.isEmpty() && std::abs(gap - partGap) > 0.01) flush();
                if (part.isEmpty()) {
                    partX = x;
                    partCells = 0;
                    partGap = gap;
                }
                const char32_t ch = c;
                part += QString::fromUcs4(&ch, 1);
                partCells += r.cw;
            }
            flush();
        }

        const qreal x = r.x * cellW_, w = cells * cellW_;
        switch (r.attr >> Attr::UnderlineShift & 7) {
            case 0: break;
            case 2:
                addRect(front, x, under - line_, w, line_, color);
                addRect(front, x, std::min(under + line_, cellH_ - line_), w, line_, color);
                break;
            case 3:
            case 4:
            case 5: {  // 波浪、点、短横用间断的线段表示
                const int style = int(r.attr >> Attr::UnderlineShift & 7);
                const qreal step = style == 5 ? cellW_ / 2 : line_ * 2;
                for (int i = 0; i * step < w; ++i)
                    if (style == 3)
                        addRect(front, x + i * step, under - (i % 2 ? line_ : 0), step, line_, color);
                    else if (i % 2 == 0)
                        addRect(front, x + i * step, under, std::min(step, w - i * step), line_, color);
                break;
            }
            default: addRect(front, x, under, w, line_, color);
        }
        if (r.attr & Attr::Strike) addRect(front, x, baseline_ * 0.68, w, line_, color);
        if (r.attr & Attr::Overline) addRect(front, x, 0, w, line_, color);
    }
    if (row.linkFrom >= 0)
        addRect(front, row.linkFrom * cellW_, under, (row.linkTo - row.linkFrom + 1) * cellW_, line_, QColor::fromRgb(QRgb(fg_)));
    if (row.selectFrom >= 0)
        addRect(back, row.selectFrom * cellW_, 0, (row.selectTo - row.selectFrom + 1) * cellW_, cellH_,
                QColor::fromRgb(QRgb(kSelection)));
    node->appendChildNode(text);
    node->appendChildNode(front);
}

void TerminalPainter::buildCursor(QSGNode* node, const Screen& screen, const View& view) {
    const Cursor& cursor = screen.cursor;
    clearNode(node);
    if (!cursor.inView) return;
    const qreal x = cursor.x * cellW_, y = cursor.y * cellH_;
    if (!view.preedit.isEmpty()) {
        // 输入法正在组字：显示在光标处，加下划线
        const qreal w = std::min(QFontMetricsF(font_).horizontalAdvance(view.preedit), view.size.width());
        auto* at = new QSGTransformNode;
        QMatrix4x4 m;
        m.translate(float(std::max(0.0, std::min(x, view.size.width() - w))), float(y));
        at->setMatrix(m);
        addRect(at, 0, 0, w, cellH_, blend(QRgb(bg_), QRgb(fg_), 0.18));
        QSGTextNode* t = window_->createTextNode();
        t->setRenderType(QSGTextNode::QtRendering);
        addText(t, view.preedit, {0, 0}, int(view.preedit.size()) * 2, font_, QColor::fromRgb(QRgb(fg_)));
        at->appendChildNode(t);
        addRect(at, 0, cellH_ - line_, w, line_, QColor::fromRgb(QRgb(fg_)));
        node->appendChildNode(at);
        return;
    }
    if (!cursor.visible || (view.focused && !view.cursorOn)) return;
    const QColor color = QColor::fromRgb(QRgb(cursor.color >= 0 ? cursor.color : fg_));
    // 光标处的字符，方块光标需要用底色重画
    Run at{cursor.x, 1, {}, -1, -1, 0};
    if (cursor.y < screen.rows.size())
        for (const Run& r : screen.rows[cursor.y].runs) {
            const bool cluster = r.attr & Attr::Cluster;
            const int n = cluster ? 1 : int(r.points.size());
            if (cursor.x < r.x || cursor.x >= r.x + n * r.cw) continue;
            const int i = (cursor.x - r.x) / r.cw;
            at = {r.x + i * r.cw, r.cw, cluster ? r.points : QList<uint>{r.points[i]}, bg_, -1,
                  r.attr & (Attr::Bold | Attr::Italic | Attr::Cluster)};
        }
    const qreal w = at.cw * cellW_;
    if (!view.focused || cursor.style == "hollow") {
        addRect(node, x, y, w, line_, color);
        addRect(node, x, y + cellH_ - line_, w, line_, color);
        addRect(node, x, y, line_, cellH_, color);
        addRect(node, x + w - line_, y, line_, cellH_, color);
    } else if (cursor.style == "bar") {
        addRect(node, x, y, line_ * 2, cellH_, color);
    } else if (cursor.style == "underline") {
        addRect(node, x, y + cellH_ - line_ * 2, w, line_ * 2, color);
    } else {
        addRect(node, x, y, w, cellH_, color);
        if (at.points.isEmpty()) return;
        auto* moved = new QSGTransformNode;
        QMatrix4x4 m;
        m.translate(0, float(y));
        moved->setMatrix(m);
        Row row;
        row.runs = {at};
        buildRow(moved, row);
        node->appendChildNode(moved);
    }
}

QSGNode* TerminalPainter::paint(QSGNode* old, QQuickWindow* window, Screen& screen, const View& view) {
    window_ = window;
    fg_ = screen.fg;
    bg_ = screen.bg;
    auto* root = static_cast<RootNode*>(old);
    if (!root) {
        root = new RootNode;
        root->back = new QSGSimpleRectNode;
        root->rows = newGroup();
        root->cursor = newGroup();
        root->appendChildNode(root->back);
        root->appendChildNode(root->rows);
        root->appendChildNode(root->cursor);
        rebuild_ = true;
    }
    root->back->setRect(QRectF({}, view.size));
    root->back->setColor(QColor::fromRgb(QRgb(bg_)));
    if (rebuild_) {
        clearNode(root->rows);
        for (int y = 0; y < screen.rows.size(); ++y) {
            auto* n = new QSGTransformNode;
            QMatrix4x4 m;
            m.translate(0, float(y * cellH_));
            n->setMatrix(m);
            root->rows->appendChildNode(n);
            screen.rows[y].dirty = true;
        }
        rebuild_ = false;
    }
    built_ = 0;
    QSGNode* n = root->rows->firstChild();
    for (Row& row : screen.rows) {
        if (row.dirty) {
            clearNode(n);
            buildRow(n, row);
            row.dirty = false;
            ++built_;
        }
        n = n->nextSibling();
    }
    buildCursor(root->cursor, screen, view);
    return root;
}
