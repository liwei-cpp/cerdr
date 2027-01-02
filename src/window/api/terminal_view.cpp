#include "terminal_view.h"

#include <QClipboard>
#include <QDateTime>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QInputMethod>
#include <QJsonArray>
#include <QQuickWindow>
#include <QStyleHints>
#include <algorithm>
#include <cmath>
#include <utility>

#include "common/protocol.h"
#include "keys.h"

using Attr = cerdr::protocol::Attr;

namespace {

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

// 点击一处链接对应的触发规则和其中的值
QString clickOn(const Link& l) {
    return !l.url.isEmpty() ? QStringLiteral("click.url") : l.folder ? QStringLiteral("click.folder") : QStringLiteral("click.path");
}
QVariantMap valuesOf(const Link& l) {
    if (!l.url.isEmpty()) return {{"url", l.url}};
    if (l.folder) return {{"path", l.path}};
    return {{"path", l.path}, {"line", l.line}};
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

    updateMetrics();

    blink_.setInterval(530);
    connect(&blink_, &QTimer::timeout, this, [this] {
        blinkOn_ = !blinkOn_;
        update();
    });
    ctrlHeld_.setSingleShot(true);
    ctrlHeld_.setInterval(300);  // 按快捷键时不闪烁
    connect(&ctrlHeld_, &QTimer::timeout, this, [this] {
        showAllLinks(QGuiApplication::queryKeyboardModifiers() == Qt::ControlModifier);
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
    connect(theme_, &Theme::changed, this, &TerminalView::applyColors);
    applyFont();
    applyColors();
    link_ = api->link();
    connect(link_, &ServerLink::message, this, &TerminalView::onMessage);
    terminals_ = api->terminals();
    connect(link_, &ServerLink::readyChanged, this, [this] {
        leave();  // 连接断开时，后台已经知道
        attach();
    });
    // 能打开的可能变了
    connect(api, &CerdrApi::modsChanged, this, qOverload<>(&TerminalView::showLinks));
    connect(api->pathKinds(), &PathKinds::changed, this, qOverload<>(&TerminalView::showLinks));
    // 相对路径按终端所在的目录查看。后台每秒才查看一次目录，因此 cd 之后画面先变，目录后变，
    // 这时鼠标不一定会再动
    connect(terminals_, &Terminals::changed, this, [this] {
        const TerminalInfo* t = terminals_->find(term_);
        if (!t || t->cwd() == linkCwd_) return;
        linkCwd_ = t->cwd();
        showLinks();
    });
    attach();
}

void TerminalView::setTerm(const QString& t) {
    if (term_ == t) return;
    detach();
    term_ = t;
    screen_.rows.clear();
    screen_.cursor = {};
    painter_.rebuild();
    emit termChanged();
    attach();
    update();
}

void TerminalView::attach() {
    if (!link_ || !link_->ready() || !isVisible() || term_.isEmpty() || cols_ <= 0 || attached_ == term_)
        return;
    attached_ = term_;
    terminals_->enter(term_);
    QJsonObject p = QJsonObject::fromVariantMap(sizeParams());
    p["term"] = term_;
    p["focused"] = hasActiveFocus();
    link_->request("term.attach", p, nullptr);
}

void TerminalView::detach() {
    const QString term = attached_;
    if (leave()) link_->request("term.detach", QJsonObject{{"term", term}}, nullptr);
}

// 返回窗口里是不是没有别的界面显示这个终端了
bool TerminalView::leave() {
    return !attached_.isEmpty() && terminals_ && terminals_->leave(std::exchange(attached_, {}));
}

QVariantMap TerminalView::sizeParams() const {
    return {{"cols", std::max(cols_, 2)},
            {"rows", std::max(rows_, 1)},
            {"cellWidth", qRound(painter_.cellWidth() * painter_.dpr())},
            {"cellHeight", qRound(painter_.cellHeight() * painter_.dpr())},
            {"scale", painter_.dpr()}};
}

void TerminalView::applyFont() {
    painter_.setFont(theme_->terminalFont(), theme_->terminalFontSize());
    updateMetrics();
}

// 其余的颜色由后台随画面给出
void TerminalView::applyColors() {
    screen_.selection = theme_->terminalSelection();
    emit backgroundChanged();  // 可能只有透明度变了
    painter_.rebuild();
    update();
}

// 在任何一个终端里缩放，对全部终端生效
QColor TerminalView::background() const {
    QColor c = QColor::fromRgb(QRgb(screen_.bg));
    if (const QColor own = theme_ ? theme_->terminalBackground() : QColor(); own.isValid() && own.rgb() == c.rgb()) c.setAlpha(own.alpha());
    return c;
}

void TerminalView::setFilled(bool on) {
    if (on == filled_) return;
    filled_ = on;
    update();
    emit filledChanged();
}

void TerminalView::zoom(int step) { theme_->setTerminalFontSize(theme_->terminalFontSize() + step); }

void TerminalView::updateMetrics() {
    painter_.measure(window() ? window()->effectiveDevicePixelRatio() : 1);
    updateGrid();
    update();
}

void TerminalView::updateGrid() {
    const int c = std::max(0, int(std::floor(width() / painter_.cellWidth())));
    const int r = std::max(0, int(std::floor(height() / painter_.cellHeight())));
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
    if (change == ItemVisibleHasChanged && !data.boolValue) showAllLinks(false);
    if (change == ItemSceneChange) {
        if (watched_) watched_->removeEventFilter(this);
        if (watched_ = data.window; watched_) watched_->installEventFilter(this);
    }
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
    if (m["full"].toBool() || screen_.rows.size() != rows) {
        screen_.rows.clear();
        screen_.rows.resize(rows);
        painter_.rebuild();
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
        screen_.rows[y] = std::move(row);
    }
    // 使用默认颜色的行内容不变，后台不会重新发送
    if (m["fg"].toInt(screen_.fg) != screen_.fg || m["bg"].toInt(screen_.bg) != screen_.bg) painter_.rebuild();
    screen_.fg = m["fg"].toInt(screen_.fg);
    if (const int bg = m["bg"].toInt(screen_.bg); bg != screen_.bg) {
        screen_.bg = bg;
        emit backgroundChanged();
    }
    mouseMode_ = m["mouse"].toBool();
    showLinks();  // 鼠标下面的内容可能变了

    const Cursor before = screen_.cursor;
    screen_.cursor = {};
    if (const QJsonObject c = m["cursor"].toObject(); !c.isEmpty())
        screen_.cursor = {c["x"].toInt(), c["y"].toInt(), true, c["visible"].toBool(),
                   c["blink"].toBool(), c["style"].toString(), c["color"].toInt(-1)};
    if (before.x != screen_.cursor.x || before.y != screen_.cursor.y || before.blink != screen_.cursor.blink ||
        before.visible != screen_.cursor.visible) {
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
        case Qt::ImCursorRectangle: return cellRect(screen_.cursor.x, screen_.cursor.y);
        case Qt::ImFont: return painter_.font();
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
    if (screen_.cursor.blink && screen_.cursor.visible && hasActiveFocus())
        blink_.start();
    else
        blink_.stop();
    update();
}

// ---- 鼠标 ----

QPoint TerminalView::cellAt(QPointF p) const {
    return {std::clamp(int(std::floor(p.x() / painter_.cellWidth())), 0, std::max(0, cols_ - 1)),
            std::clamp(int(std::floor(p.y() / painter_.cellHeight())), 0, std::max(0, rows_ - 1))};
}

QRectF TerminalView::cellRect(int x, int y, int cells) const {
    return {x * painter_.cellWidth(), y * painter_.cellHeight(), cells * painter_.cellWidth(), painter_.cellHeight()};
}

void TerminalView::sendMouse(const char* action, int button, QPointF p, Qt::KeyboardModifiers mods) {
    sendTerm("mouse", {{"action", action}, {"button", button}, {"mods", modsOf(mods)},
                       {"x", p.x() / painter_.cellWidth()}, {"y", p.y() / painter_.cellHeight()}});
}

void TerminalView::mousePressEvent(QMouseEvent* e) {
    forceActiveFocus(Qt::MouseFocusReason);
    const QPoint cell = cellAt(e->position());
    if (e->button() == Qt::LeftButton && e->modifiers() & Qt::ControlModifier) {
        const Link link = linkAt(cell);
        if (!link.isEmpty()) return emit linkActivated(clickOn(link), valuesOf(link));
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

// 鼠标所在的网址或路径加下划线，按住 Ctrl 时变成小手，表示点击就会打开
void TerminalView::showLinks(bool ctrl) {
    QVector<QVector<Row::Range>> shown(screen_.rows.size());
    const auto show = [&](const Line& line, const Link& link) {
        int y = -1;
        for (qsizetype i = link.from; i < link.from + link.size; ++i) {
            const Cell& c = line.cells[i];
            if (c.y == y) shown[y].back().to = std::max(shown[y].back().to, c.to);
            else shown[y = c.y].append({c.from, c.to});
        }
    };
    if (allLinks_)
        for (int y = 0; y < screen_.rows.size();) {
            const Line line = lineAt(y);
            for (const Link& link : linksIn(line)) show(line, link);
            y = line.last + 1;
        }
    bool clickable = false;
    if (hover_) {
        Line line;
        const Link link = linkAt(cellAt(*hover_), &line);
        clickable = ctrl && !link.isEmpty();
        if (!allLinks_ && !link.isEmpty()) show(line, link);
    }
    for (int y = 0; y < screen_.rows.size(); ++y) {
        Row& row = screen_.rows[y];
        if (row.links == shown[y]) continue;
        row.links = std::move(shown[y]);
        row.dirty = true;
        update();
    }
    const Qt::CursorShape shape = clickable    ? Qt::PointingHandCursor
                                  : mouseMode_ ? Qt::ArrowCursor
                                               : Qt::IBeamCursor;
    if (cursor().shape() != shape) setCursor(shape);
}

void TerminalView::showLinks() {
    // Qt 补发的悬停事件中没有 Ctrl 的状态，因此直接查询
    showLinks(hover_ && QGuiApplication::queryKeyboardModifiers() & Qt::ControlModifier);
}

void TerminalView::showAllLinks(bool on) {
    ctrlHeld_.stop();
    if (allLinks_ == on) return;
    allLinks_ = on;
    showLinks();
}

// 键盘可能在别的面板中，因此从窗口得知按下和松开 Ctrl
bool TerminalView::eventFilter(QObject* o, QEvent* e) {
    const bool press = e->type() == QEvent::KeyPress;
    if (isVisible() && (press || e->type() == QEvent::KeyRelease)) {
        const auto* key = static_cast<QKeyEvent*>(e);
        if (key->key() != Qt::Key_Control) {
            if (press) showAllLinks(false);  // 是快捷键
        } else if (!key->isAutoRepeat()) {
            showAllLinks(false);
            if (press) ctrlHeld_.start();
            showLinks(press);
        }
    } else if (e->type() == QEvent::FocusOut) {
        showAllLinks(false);  // 松开时不会再通知这个窗口
    }
    return QQuickItem::eventFilter(o, e);
}

void TerminalView::hoverEnterEvent(QHoverEvent* e) {
    hover_ = e->position();
    showLinks();
    QQuickItem::hoverEnterEvent(e);
}

void TerminalView::hoverLeaveEvent(QHoverEvent* e) {
    hover_.reset();
    showLinks();
    QQuickItem::hoverLeaveEvent(e);
}

void TerminalView::hoverMoveEvent(QHoverEvent* e) {
    const QPoint cell = cellAt(e->position());
    hover_ = e->position();
    showLinks();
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
    wheelRest_ += e->pixelDelta().y() ? -e->pixelDelta().y() / painter_.cellHeight()
                                      : -e->angleDelta().y() / 120.0 * 3;
    const int lines = int(wheelRest_);
    if (!lines) return;
    wheelRest_ -= lines;
    sendTerm("wheel", {{"lines", lines}, {"mods", modsOf(e->modifiers())},
                       {"x", e->position().x() / painter_.cellWidth()}, {"y", e->position().y() / painter_.cellHeight()}});
}

void TerminalView::scrollTo(qreal position) {
    sendTerm("scroll", {{"to", qRound64(qBound(0.0, position, 1.0) * total_)}});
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

// ---- 内容 ----

// 一行的文字。columns 中是每个 QChar 所在的列
QString TerminalView::rowText(int y, QVector<int>* columns) const {
    QString s;
    int x = 0;
    const auto put = [&](const QString& text, int column) {
        s += text;
        if (columns) columns->insert(columns->size(), text.size(), column);
    };
    for (const Run& r : screen_.rows[y].runs) {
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
    for (int y = 0; y < screen_.rows.size(); ++y) all += rowText(y, nullptr) + QLatin1Char('\n');
    return all;
}

// 一行写满，并且下一行从第一列开始时，看作连在一起
TerminalView::Line TerminalView::lineAt(int y) const {
    const auto full = [this](int y) {
        QVector<int> columns;
        const QString s = rowText(y, &columns);
        return !columns.isEmpty() && columns.back() >= cols_ - 2 && !s.back().isSpace();
    };
    const auto continues = [&](int y) {  // 第 y 行接着上一行
        const QString s = rowText(y, nullptr);
        return !s.isEmpty() && !s.front().isSpace() && full(y - 1);
    };
    int first = y;
    while (first > 0 && continues(first)) --first;
    Line line;
    line.last = y;
    while (line.last + 1 < screen_.rows.size() && continues(line.last + 1)) ++line.last;
    for (int row = first; row <= line.last; ++row) {
        QVector<int> columns;
        line.text += rowText(row, &columns);
        if (columns.isEmpty()) continue;
        const Run& end = screen_.rows[row].runs.back();
        columns.append(end.x + int(end.attr & Attr::Cluster ? 1 : end.points.size()) * end.cw);
        for (qsizetype i = 0; i + 1 < columns.size(); ++i)
            line.cells.append({row, columns[i], std::max(columns[i], columns[i + 1] - 1)});
    }
    return line;
}

QVector<Link> TerminalView::linksIn(const Line& line) const {
    CerdrApi* const api = CerdrApi::of(this);
    const TerminalInfo* t = api->terminals()->find(term_);
    if (!t) return {};
    const auto handled = [api](const Link& l) { return api->handles(clickOn(l), valuesOf(l)); };
    const QString machine = term_.section('/', 0, 0);
    QVector<Link> links;
    for (Link l : findLinks(line.text, t->cwd())) {
        if (l.url.isEmpty()) {
            Link folder = l;
            folder.folder = true;
            const bool opensFile = handled(l), opensFolder = handled(folder);
            if (!opensFile && !opensFolder) continue;  // 不论是什么都打不开，不用查看
            const PathKinds::Kind kind = api->pathKinds()->of(machine, l.path);
            if (kind == PathKinds::Folder) l = folder;
            if (!(kind == PathKinds::File ? opensFile : kind == PathKinds::Folder && opensFolder)) continue;
        } else if (!handled(l)) {
            continue;
        }
        links.append(l);
    }
    return links;
}

Link TerminalView::linkAt(QPoint cell, Line* line) const {
    if (cell.y() >= screen_.rows.size()) return {};
    const Line all = lineAt(cell.y());
    if (line) *line = all;
    for (qsizetype i = 0; i < all.cells.size(); ++i)
        if (const Cell& c = all.cells[i]; c.y == cell.y() && c.from <= cell.x() && cell.x() <= c.to)
            for (const Link& l : linksIn(all))
                if (l.from <= i && i < l.from + l.size) return l;
    return {};
}

QSGNode* TerminalView::updatePaintNode(QSGNode* old, UpdatePaintNodeData*) {
    QElapsedTimer timer;
    timer.start();
    QSGNode* node = painter_.paint(old, window(), screen_, {size(), preedit_, filled_ ? background() : QColor(Qt::transparent), hasActiveFocus(), blinkOn_});
    if (painter_.built()) {
        ++paintCount_;
        lastPaintRows_ = painter_.built();
        lastPaintMs_ = double(timer.nsecsElapsed()) / 1e6;
    }
    return node;
}
