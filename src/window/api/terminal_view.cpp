#include "terminal_view.h"

#include <QClipboard>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QInputMethod>
#include <QJsonArray>
#include <QQuickWindow>
#include <QSGSimpleRectNode>
#include <QSGTextNode>
#include <QStyleHints>
#include <QTextLayout>
#include <cmath>

#include "common/protocol.h"
#include "keys.h"

using Attr = cerdr::protocol::Attr;

namespace {

constexpr int kSelection = 0x3a5a8c;

int modsOf(Qt::KeyboardModifiers m) {
    return (m & Qt::ShiftModifier ? 1 : 0) | (m & Qt::ControlModifier ? 2 : 0) |
           (m & Qt::AltModifier ? 4 : 0) | (m & Qt::MetaModifier ? 8 : 0);
}

int buttonOf(Qt::MouseButton b) {
    switch (b) {
        case Qt::LeftButton: return 1;
        case Qt::RightButton: return 2;
        case Qt::MiddleButton: return 3;
        case Qt::BackButton: return 8;
        case Qt::ForwardButton: return 9;
        default: return 0;
    }
}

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

TerminalView::TerminalView(QQuickItem* parent) : QQuickItem(parent) {
    setFlag(ItemHasContents);
    setFlag(ItemAcceptsInputMethod);
    setFlag(ItemIsFocusScope, false);
    setActiveFocusOnTab(true);
    setAcceptedMouseButtons(Qt::AllButtons);
    setAcceptHoverEvents(true);
    setClip(true);
    setCursor(Qt::IBeamCursor);

    font_.setStyleHint(QFont::Monospace);
    font_.setKerning(false);
    updateMetrics();

    blink_.setInterval(530);
    connect(&blink_, &QTimer::timeout, this, [this] {
        blinkOn_ = !blinkOn_;
        update();
    });
    autoScroll_.setInterval(40);
    connect(&autoScroll_, &QTimer::timeout, this, [this] {
        const int lines = dragPos_.y() < 0 ? -1 : 1;
        sendTerm("scroll", {{"lines", lines}});
        lastCell_ = {-1, -1};
        extendSelection(dragPos_);
    });
    // 拖动窗口边框时尺寸连续变化，稍等再通知，避免程序反复重排
    resize_.setSingleShot(true);
    resize_.setInterval(30);
    connect(&resize_, &QTimer::timeout, this, [this] {
        if (attached_ == term_ && !term_.isEmpty())
            sendTerm("resize", QJsonObject::fromVariantMap(sizeParams()));
    });
}

void TerminalView::componentComplete() {
    QQuickItem::componentComplete();
    CerdrApi* api = CerdrApi::of(this);
    theme_ = api->theme();
    connect(theme_, &Theme::terminalFontChanged, this, &TerminalView::applyFont);
    applyFont();
    link_ = api->link();
    connect(link_, &ServerLink::message, this, &TerminalView::onMessage);
    connect(link_, &ServerLink::readyChanged, this, [this] {
        attached_.clear();
        attach();
    });
    attach();
}

void TerminalView::setTerm(const QString& t) {
    if (term_ == t) return;
    detach();
    term_ = t;
    lines_.clear();
    cursor_ = {};
    rebuild_ = true;
    emit termChanged();
    attach();
    update();
}

void TerminalView::attach() {
    if (!link_ || !link_->ready() || !isVisible() || term_.isEmpty() || cols_ <= 0 || attached_ == term_)
        return;
    attached_ = term_;
    QJsonObject p = QJsonObject::fromVariantMap(sizeParams());
    p["term"] = term_;
    p["focused"] = hasActiveFocus();
    link_->request("term.attach", p, nullptr);
}

void TerminalView::detach() {
    if (link_ && !attached_.isEmpty())
        link_->request("term.detach", QJsonObject{{"term", attached_}}, nullptr);
    attached_.clear();
}

QVariantMap TerminalView::sizeParams() const {
    return {{"cols", std::max(cols_, 2)},
            {"rows", std::max(rows_, 1)},
            {"cellWidth", qRound(cellW_ * dpr_)},
            {"cellHeight", qRound(cellH_ * dpr_)}};
}

void TerminalView::applyFont() {
    font_.setFamily(theme_->terminalFont());
    font_.setPointSizeF(theme_->terminalFontSize());
    updateMetrics();
}

// 在任何一个终端里缩放，对全部终端生效
void TerminalView::zoom(int step) { theme_->setTerminalFontSize(theme_->terminalFontSize() + step); }

// 格子的宽高取整到物理像素，文字才能清晰并且左右对齐
void TerminalView::updateMetrics() {
    dpr_ = window() ? window()->effectiveDevicePixelRatio() : 1;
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
    updateGrid();
    update();
}

void TerminalView::updateGrid() {
    const int c = std::max(0, int(std::floor(width() / cellW_)));
    const int r = std::max(0, int(std::floor(height() / cellH_)));
    if (c == cols_ && r == rows_) return;
    const bool first = cols_ <= 0 || rows_ <= 0;
    cols_ = c;
    rows_ = r;
    if (cols_ <= 0 || rows_ <= 0) return;
    emit gridChanged();
    if (first || attached_ != term_)
        attach();
    else
        resize_.start();
}

void TerminalView::geometryChange(const QRectF& now, const QRectF& before) {
    QQuickItem::geometryChange(now, before);
    updateGrid();
    update();
}

void TerminalView::itemChange(ItemChange change, const ItemChangeData& data) {
    if (change == ItemDevicePixelRatioHasChanged || (change == ItemSceneChange && data.window))
        updateMetrics();
    if (change == ItemVisibleHasChanged) data.boolValue ? attach() : detach();
    QQuickItem::itemChange(change, data);
}

// ---- 来自 server 的消息 ----

void TerminalView::onMessage(const QJsonObject& m) {
    if (term_.isEmpty() || m["term"].toString() != term_) return;
    const QString type = m["t"].toString();
    if (type == "term.screen")
        applyScreen(m);
    else if (type == "clipboard.write")
        QGuiApplication::clipboard()->setText(m["text"].toString());
}

void TerminalView::applyScreen(const QJsonObject& m) {
    const int rows = m["rows"].toInt();
    if (m["full"].toBool() || lines_.size() != rows) {
        lines_.clear();
        lines_.resize(rows);
        rebuild_ = true;
    }
    for (const auto& v : m["lines"].toArray()) {
        const QJsonArray line = v.toArray();
        const int y = line[0].toInt(-1);
        if (y < 0 || y >= rows) continue;
        Row row;
        const QJsonArray runs = line[1].toArray();
        row.runs.reserve(runs.size());
        for (const auto& rv : runs) {
            const QJsonArray r = rv.toArray();
            row.runs.append({r[0].toInt(), r[1].toInt(1), r[2].toString().toUcs4(), r[3].toInt(-1),
                             r[4].toInt(-1), quint32(r[5].toInt())});
        }
        if (line.size() > 2) {
            row.selectFrom = line[2].toArray()[0].toInt();
            row.selectTo = line[2].toArray()[1].toInt();
        }
        lines_[y] = std::move(row);
    }
    fg_ = m["fg"].toInt(fg_);
    if (const int bg = m["bg"].toInt(bg_); bg != bg_) {
        bg_ = bg;
        emit backgroundChanged();
    }
    mouseMode_ = m["mouse"].toBool();
    setCursor(mouseMode_ ? Qt::ArrowCursor : Qt::IBeamCursor);

    const Cursor before = cursor_;
    cursor_ = {};
    if (const QJsonObject c = m["cursor"].toObject(); !c.isEmpty())
        cursor_ = {c["x"].toInt(), c["y"].toInt(), true, c["visible"].toBool(),
                   c["blink"].toBool(), c["style"].toString(), c["color"].toInt(-1)};
    if (before.x != cursor_.x || before.y != cursor_.y || before.blink != cursor_.blink ||
        before.visible != cursor_.visible) {
        restartBlink();
        if (hasActiveFocus()) QGuiApplication::inputMethod()->update(Qt::ImCursorRectangle);
    }
    const QJsonArray s = m["scroll"].toArray();
    if (s[0].toInteger() != total_ || s[1].toInteger() != offset_ || s[2].toInteger() != shown_) {
        total_ = s[0].toInteger();
        offset_ = s[1].toInteger();
        shown_ = s[2].toInteger();
        emit scrollChanged();
    }
    update();
}

void TerminalView::sendTerm(const char* type, QJsonObject m) {
    if (!link_ || term_.isEmpty()) return;
    m["t"] = QLatin1String("term.") + QLatin1String(type);
    m["term"] = term_;
    link_->send(m);
}

// ---- 键盘和输入法 ----

void TerminalView::keyPressEvent(QKeyEvent* e) {
    const auto mods = e->modifiers() & ~Qt::KeypadModifier;
    if (mods == (Qt::ControlModifier | Qt::ShiftModifier)) {
        if (e->key() == Qt::Key_C) return copy();
        if (e->key() == Qt::Key_V) return paste();
        if (e->key() == Qt::Key_A) return sendTerm("select", {{"action", "all"}});
    }
    if (mods & Qt::ControlModifier && !(mods & Qt::AltModifier)) {
        if (e->key() == Qt::Key_Plus || e->key() == Qt::Key_Equal) return zoom(1);
        if (e->key() == Qt::Key_Minus && mods == Qt::ControlModifier) return zoom(-1);
    }
    if (mods == Qt::ShiftModifier) {
        const int page = std::max(1, rows_ - 1);
        if (e->key() == Qt::Key_PageUp) return sendTerm("scroll", {{"lines", -page}});
        if (e->key() == Qt::Key_PageDown) return sendTerm("scroll", {{"lines", page}});
        if (e->key() == Qt::Key_Insert)
            return pasteText(QGuiApplication::clipboard()->text(QClipboard::Selection));
    }
    sendKey(e, false);
    restartBlink();
}

void TerminalView::keyReleaseEvent(QKeyEvent* e) {
    if (!e->isAutoRepeat()) sendKey(e, true);
}

void TerminalView::sendKey(QKeyEvent* e, bool release) {
    const KeyInfo key = keyInfo(*e);
    QString text = e->text();
    // Ctrl 组合键的文字是控制字符，由 server 根据按键编码
    if (!text.isEmpty() && (text[0].unicode() < 0x20 || text[0].unicode() == 0x7f)) text.clear();
    if (key.name.isEmpty() && text.isEmpty()) return e->ignore();
    sendTerm("key", {{"key", key.name},
                     {"text", text},
                     {"base", int(key.base)},
                     {"mods", modsOf(e->modifiers())},
                     {"action", release ? "release" : e->isAutoRepeat() ? "repeat" : "press"}});
    e->accept();
}

void TerminalView::inputMethodEvent(QInputMethodEvent* e) {
    if (!e->commitString().isEmpty()) sendTerm("text", {{"text", e->commitString()}});
    if (preedit_ != e->preeditString()) {
        preedit_ = e->preeditString();
        update();
    }
    e->accept();
}

QVariant TerminalView::inputMethodQuery(Qt::InputMethodQuery q) const {
    switch (q) {
        case Qt::ImEnabled: return true;
        case Qt::ImCursorRectangle: return cellRect(cursor_.x, cursor_.y);
        case Qt::ImFont: return font_;
        case Qt::ImHints:
            return int(Qt::ImhNoPredictiveText | Qt::ImhNoAutoUppercase | Qt::ImhMultiLine);
        default: return QQuickItem::inputMethodQuery(q);
    }
}

void TerminalView::focusInEvent(QFocusEvent* e) {
    QQuickItem::focusInEvent(e);
    sendTerm("focus", {{"focused", true}});
    restartBlink();
}

void TerminalView::focusOutEvent(QFocusEvent* e) {
    QQuickItem::focusOutEvent(e);
    preedit_.clear();
    sendTerm("focus", {{"focused", false}});
    restartBlink();
}

void TerminalView::restartBlink() {
    blinkOn_ = true;
    if (cursor_.blink && cursor_.visible && hasActiveFocus())
        blink_.start();
    else
        blink_.stop();
    update();
}

// ---- 鼠标 ----

QPoint TerminalView::cellAt(QPointF p) const {
    return {std::clamp(int(std::floor(p.x() / cellW_)), 0, std::max(0, cols_ - 1)),
            std::clamp(int(std::floor(p.y() / cellH_)), 0, std::max(0, rows_ - 1))};
}

QRectF TerminalView::cellRect(int x, int y, int cells) const {
    return {x * cellW_, y * cellH_, cells * cellW_, cellH_};
}

void TerminalView::sendMouse(const char* action, int button, QPointF p, Qt::KeyboardModifiers mods) {
    sendTerm("mouse", {{"action", action}, {"button", button}, {"mods", modsOf(mods)},
                       {"x", p.x() / cellW_}, {"y", p.y() / cellH_}});
}

void TerminalView::mousePressEvent(QMouseEvent* e) {
    forceActiveFocus(Qt::MouseFocusReason);
    const QPoint cell = cellAt(e->position());
    if (e->button() == Qt::LeftButton && e->modifiers() & Qt::ControlModifier) {
        const Link link = linkAt(cell);
        if (!link.url.isEmpty()) return emit linkActivated("click.url", {{"url", link.url}});
        if (!link.path.isEmpty()) return emit linkActivated("click.path", {{"path", link.path}, {"line", link.line}});
    }
    // 程序需要鼠标时交给程序；按住 Shift 仍可选取文字
    if (mouseMode_ && !(e->modifiers() & Qt::ShiftModifier)) {
        reportedButton_ = buttonOf(e->button());
        lastCell_ = cell;
        return sendMouse("press", reportedButton_, e->position(), e->modifiers());
    }
    if (e->button() == Qt::MiddleButton)
        return pasteText(QGuiApplication::clipboard()->text(QClipboard::Selection));
    if (e->button() != Qt::LeftButton) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const bool again = now - lastClick_ < QGuiApplication::styleHints()->mouseDoubleClickInterval() &&
                       cell == lastCell_;
    clicks_ = again ? clicks_ % 3 + 1 : 1;
    lastClick_ = now;
    lastCell_ = cell;
    selecting_ = true;
    dragged_ = clicks_ > 1;
    sendTerm("select", {{"action", "start"},
                        {"kind", clicks_ == 2 ? "word" : clicks_ == 3 ? "line" : "char"},
                        {"x", cell.x()}, {"y", cell.y()}});
}

void TerminalView::extendSelection(QPointF p) {
    const QPoint cell = cellAt(p);
    if (cell == lastCell_) return;
    lastCell_ = cell;
    dragged_ = true;
    sendTerm("select", {{"action", "extend"}, {"x", cell.x()}, {"y", cell.y()}});
}

void TerminalView::mouseMoveEvent(QMouseEvent* e) {
    if (reportedButton_) {
        const QPoint cell = cellAt(e->position());
        if (cell == lastCell_) return;
        lastCell_ = cell;
        return sendMouse("move", reportedButton_, e->position(), e->modifiers());
    }
    if (!selecting_) return;
    dragPos_ = e->position();
    extendSelection(dragPos_);
    // 拖到上下边缘之外时继续滚动
    if (dragPos_.y() < 0 || dragPos_.y() > height()) {
        if (!autoScroll_.isActive()) autoScroll_.start();
    } else {
        autoScroll_.stop();
    }
}

void TerminalView::mouseReleaseEvent(QMouseEvent* e) {
    if (reportedButton_) {
        sendMouse("release", reportedButton_, e->position(), e->modifiers());
        reportedButton_ = 0;
        return;
    }
    autoScroll_.stop();
    if (!selecting_) return;
    selecting_ = false;
    QClipboard* clip = QGuiApplication::clipboard();
    if (!dragged_ || !link_ || !clip->supportsSelection()) return;
    link_->request("term.copy", QJsonObject{{"term", term_}},
                   [clip](const QJsonObject& ok, const QString&) {
                       if (const QString t = ok["text"].toString(); !t.isEmpty())
                           clip->setText(t, QClipboard::Selection);
                   });
}

void TerminalView::hoverMoveEvent(QHoverEvent* e) {
    const QPoint cell = cellAt(e->position());
    const bool link = e->modifiers() & Qt::ControlModifier && !linkAt(cell).isEmpty();
    setCursor(link ? Qt::PointingHandCursor : Qt::IBeamCursor);
    if (!mouseMode_) return;
    if (cell == lastCell_) return;
    lastCell_ = cell;
    sendMouse("move", 0, e->position(), e->modifiers());
}

void TerminalView::wheelEvent(QWheelEvent* e) {
    if (e->modifiers() == Qt::ControlModifier) {
        if (e->angleDelta().y()) zoom(e->angleDelta().y() > 0 ? 1 : -1);
        return;
    }
    // 触摸板给出像素，鼠标滚轮给出角度；不足一行的部分留到下次
    wheelRest_ += e->pixelDelta().y() ? -e->pixelDelta().y() / cellH_
                                      : -e->angleDelta().y() / 120.0 * 3;
    const int lines = int(wheelRest_);
    if (!lines) return;
    wheelRest_ -= lines;
    sendTerm("wheel", {{"lines", lines}, {"mods", modsOf(e->modifiers())},
                       {"x", e->position().x() / cellW_}, {"y", e->position().y() / cellH_}});
}

void TerminalView::copy() {
    if (!link_ || term_.isEmpty()) return;
    link_->request("term.copy", QJsonObject{{"term", term_}},
                   [](const QJsonObject& ok, const QString&) {
                       if (const QString t = ok["text"].toString(); !t.isEmpty())
                           QGuiApplication::clipboard()->setText(t);
                   });
}

void TerminalView::paste() { pasteText(QGuiApplication::clipboard()->text()); }

void TerminalView::pasteText(const QString& t) {
    if (!t.isEmpty()) sendTerm("paste", {{"text", t}});
}

// ---- 绘制 ----

// 一行的文字。columns 中是每个 QChar 所在的列
QString TerminalView::rowText(int y, QVector<int>* columns) const {
    QString s;
    int x = 0;
    const auto put = [&](const QString& text, int column) {
        s += text;
        if (columns) columns->insert(columns->size(), text.size(), column);
    };
    for (const Run& r : lines_[y].runs) {
        for (; x < r.x; ++x) put(QStringLiteral(" "), x);
        const bool cluster = r.attr & Attr::Cluster;
        for (const uint c : r.points) {
            put(QString::fromUcs4(reinterpret_cast<const char32_t*>(&c), 1), x);
            if (!cluster) x += r.cw;
        }
        if (cluster) x += r.cw;
    }
    return s;
}

QString TerminalView::plainText() const {
    QString all;
    for (int y = 0; y < lines_.size(); ++y) all += rowText(y, nullptr) + QLatin1Char('\n');
    return all;
}

// 长的网址会折成几行：一行写满，并且下一行从第一列开始时，看作连在一起
Link TerminalView::linkAt(QPoint cell) const {
    const TerminalInfo* t = CerdrApi::of(this)->terminals()->find(term_);
    if (!t || cell.y() >= lines_.size()) return {};
    constexpr int kMaxRows = 8;
    const auto full = [this](int y) {
        QVector<int> columns;
        const QString s = rowText(y, &columns);
        return !columns.isEmpty() && columns.back() >= cols_ - 2 && !s.back().isSpace();
    };
    const auto continues = [&](int y) {  // 第 y 行接着上一行
        const QString s = rowText(y, nullptr);
        return !s.isEmpty() && !s.front().isSpace() && full(y - 1);
    };
    int first = cell.y(), last = cell.y();
    while (first > 0 && last - first < kMaxRows && continues(first)) --first;
    while (last + 1 < lines_.size() && last - first < kMaxRows && continues(last + 1)) ++last;
    QString text;
    qsizetype position = -1;
    for (int y = first; y <= last; ++y) {
        QVector<int> columns;
        const QString s = rowText(y, &columns);
        if (y == cell.y())
            for (qsizetype i = 0; i < columns.size() && columns[i] <= cell.x(); ++i) position = text.size() + i;
        text += s;
        if (y == cell.y() && (columns.isEmpty() || cell.x() > columns.back() + 1)) return {};
    }
    return position < 0 ? Link{} : findLink(text, position, t->cwd());
}

QColor TerminalView::blend(QRgb a, QRgb b, qreal t) const {
    const auto mix = [t](int x, int y) { return int(x * (1 - t) + y * t); };
    return QColor(mix(qRed(a), qRed(b)), mix(qGreen(a), qGreen(b)), mix(qBlue(a), qBlue(b)));
}

// 字符的自然宽度。中文等字符在回退字体中宽度往往不是两格，需要补足
qreal TerminalView::advance(uint c, bool bold) {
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
const QFont& TerminalView::fontFor(bool bold, bool italic, qreal gap) {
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
const TerminalView::Fit& TerminalView::fitFor(const QString& text, qreal room, bool bold, bool italic) {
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

void TerminalView::addText(QSGTextNode* node, const QString& text, QPointF at, int cells,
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
bool TerminalView::drawBox(QSGNode* node, uint c, qreal x, const QColor& color) {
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

bool TerminalView::blankAt(const Row& row, int x) {
    for (const Run& r : row.runs) {
        const bool cluster = r.attr & Attr::Cluster;
        const int n = cluster ? 1 : int(r.points.size());
        if (x >= r.x && x < r.x + n * r.cw) return !cluster && r.points[(x - r.x) / r.cw] == ' ';
    }
    return true;
}

void TerminalView::buildRow(QSGNode* node, const Row& row) {
    QSGNode* back = newGroup();
    QSGNode* front = newGroup();
    QSGTextNode* text = window()->createTextNode();
    // 原生绘制更清晰，但只适合整数倍缩放
    text->setRenderType(qFuzzyCompare(dpr_, std::round(dpr_)) ? QSGTextNode::NativeRendering
                                                              : QSGTextNode::QtRendering);
    node->appendChildNode(back);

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
        const qreal under = std::min(baseline_ + line_ * 2, cellH_ - line_);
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
    if (row.selectFrom >= 0)
        addRect(back, row.selectFrom * cellW_, 0, (row.selectTo - row.selectFrom + 1) * cellW_, cellH_,
                QColor::fromRgb(QRgb(kSelection)));
    node->appendChildNode(text);
    node->appendChildNode(front);
}

void TerminalView::buildCursor(QSGNode* node) {
    clearNode(node);
    if (!cursor_.inView) return;
    const qreal x = cursor_.x * cellW_, y = cursor_.y * cellH_;
    if (!preedit_.isEmpty()) {
        // 输入法正在组字：显示在光标处，加下划线
        const qreal w = std::min(QFontMetricsF(font_).horizontalAdvance(preedit_), width());
        auto* at = new QSGTransformNode;
        QMatrix4x4 m;
        m.translate(float(std::max(0.0, std::min(x, width() - w))), float(y));
        at->setMatrix(m);
        addRect(at, 0, 0, w, cellH_, blend(QRgb(bg_), QRgb(fg_), 0.18));
        QSGTextNode* t = window()->createTextNode();
        t->setRenderType(QSGTextNode::QtRendering);
        addText(t, preedit_, {0, 0}, int(preedit_.size()) * 2, font_, QColor::fromRgb(QRgb(fg_)));
        at->appendChildNode(t);
        addRect(at, 0, cellH_ - line_, w, line_, QColor::fromRgb(QRgb(fg_)));
        node->appendChildNode(at);
        return;
    }
    if (!cursor_.visible || (hasActiveFocus() && !blinkOn_)) return;
    const QColor color = QColor::fromRgb(QRgb(cursor_.color >= 0 ? cursor_.color : fg_));
    // 光标处的字符，方块光标需要用底色重画
    Run at{cursor_.x, 1, {}, -1, -1, 0};
    if (cursor_.y < lines_.size())
        for (const Run& r : lines_[cursor_.y].runs) {
            const bool cluster = r.attr & Attr::Cluster;
            const int n = cluster ? 1 : int(r.points.size());
            if (cursor_.x < r.x || cursor_.x >= r.x + n * r.cw) continue;
            const int i = (cursor_.x - r.x) / r.cw;
            at = {r.x + i * r.cw, r.cw, cluster ? r.points : QList<uint>{r.points[i]}, bg_, -1,
                  r.attr & (Attr::Bold | Attr::Italic | Attr::Cluster)};
        }
    const qreal w = at.cw * cellW_;
    if (!hasActiveFocus() || cursor_.style == "hollow") {
        addRect(node, x, y, w, line_, color);
        addRect(node, x, y + cellH_ - line_, w, line_, color);
        addRect(node, x, y, line_, cellH_, color);
        addRect(node, x + w - line_, y, line_, cellH_, color);
    } else if (cursor_.style == "bar") {
        addRect(node, x, y, line_ * 2, cellH_, color);
    } else if (cursor_.style == "underline") {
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

QSGNode* TerminalView::updatePaintNode(QSGNode* old, UpdatePaintNodeData*) {
    QElapsedTimer timer;
    timer.start();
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
    root->back->setRect(boundingRect());
    root->back->setColor(background());
    if (rebuild_) {
        clearNode(root->rows);
        for (int y = 0; y < lines_.size(); ++y) {
            auto* n = new QSGTransformNode;
            QMatrix4x4 m;
            m.translate(0, float(y * cellH_));
            n->setMatrix(m);
            root->rows->appendChildNode(n);
            lines_[y].dirty = true;
        }
        rebuild_ = false;
    }
    int built = 0;
    QSGNode* n = root->rows->firstChild();
    for (Row& row : lines_) {
        if (row.dirty) {
            clearNode(n);
            buildRow(n, row);
            row.dirty = false;
            ++built;
        }
        n = n->nextSibling();
    }
    buildCursor(root->cursor);
    if (built) {
        ++paintCount_;
        lastPaintRows_ = built;
        lastPaintMs_ = double(timer.nsecsElapsed()) / 1e6;
    }
    return root;
}
