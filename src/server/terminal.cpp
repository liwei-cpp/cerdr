#include "server/terminal.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <stdexcept>
#include <unordered_map>
#include <utility>

#include "common/protocol.h"

namespace cerdr {
namespace {

using protocol::Attr;

// 历史输出最多占用的内存，120 列时约 7000 到 9000 行。不设置时终端库只保留几百行
constexpr std::size_t kScrollbackBytes = 10'000'000;

void check(GhosttyResult r, const char* what) {
    if (r != GHOSTTY_SUCCESS)
        throw std::runtime_error(std::string("libghostty-vt: ") + what + " " + std::to_string(r));
}

GhosttyString str(std::string_view s) {
    return {reinterpret_cast<const uint8_t*>(s.data()), s.size()};
}
std::string_view view(GhosttyString s) {
    return {reinterpret_cast<const char*>(s.ptr), s.len};
}
int rgb(GhosttyColorRgb c) { return c.r << 16 | c.g << 8 | c.b; }
GhosttyColorRgb colorOf(int n) {
    return {static_cast<uint8_t>(n >> 16), static_cast<uint8_t>(n >> 8), static_cast<uint8_t>(n)};
}

void appendEscaped(std::string& out, std::string_view s) {
    static constexpr char hex[] = "0123456789abcdef";
    for (const char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (u < 0x20) {
            out += "\\u00";
            out += hex[u >> 4];
            out += hex[u & 15];
        } else {
            out += c;
        }
    }
}

const std::unordered_map<std::string_view, GhosttyKey>& keyNames() {
    static const std::unordered_map<std::string_view, GhosttyKey> names{
#include "server/key_names.inc"
    };
    return names;
}

template <class Fn>
const void* fnPtr(Fn* f) {
    return reinterpret_cast<const void*>(f);
}

}  // namespace

Terminal::Terminal(TerminalSize size, Events events) : size_(size), events_(std::move(events)) {
    check(ghostty_terminal_new(nullptr, &term_, static_cast<uint16_t>(size.cols),
                               static_cast<uint16_t>(size.rows)),
          "terminal_new");
    check(ghostty_render_state_new(nullptr, &render_), "render_state_new");
    check(ghostty_render_state_row_iterator_new(nullptr, &rowIter_), "row_iterator_new");
    check(ghostty_render_state_row_cells_new(nullptr, &cells_), "row_cells_new");
    check(ghostty_key_encoder_new(nullptr, &keyEncoder_), "key_encoder_new");
    check(ghostty_key_event_new(nullptr, &keyEvent_), "key_event_new");
    check(ghostty_mouse_encoder_new(nullptr, &mouseEncoder_), "mouse_encoder_new");
    check(ghostty_mouse_event_new(nullptr, &mouseEvent_), "mouse_event_new");

    const auto set = [this](GhosttyTerminalOption o, const void* v) {
        check(ghostty_terminal_set(term_, o, v), "terminal_set");
    };
    set(GHOSTTY_TERMINAL_OPT_USERDATA, this);
    set(GHOSTTY_TERMINAL_OPT_SCROLLBACK_MAX_BYTES, &kScrollbackBytes);
    const GhosttyString terminfo = str("xterm-256color");
    set(GHOSTTY_TERMINAL_OPT_TERMINFO_NAME, &terminfo);

    set(GHOSTTY_TERMINAL_OPT_WRITE_PTY,
        fnPtr(+[](GhosttyTerminal, void* u, const uint8_t* d, size_t n) {
            static_cast<Terminal*>(u)->events_.reply({reinterpret_cast<const char*>(d), n});
        }));
    set(GHOSTTY_TERMINAL_OPT_BELL, fnPtr(+[](GhosttyTerminal, void* u) {
            static_cast<Terminal*>(u)->events_.bell();
        }));
    set(GHOSTTY_TERMINAL_OPT_TITLE_CHANGED, fnPtr(+[](GhosttyTerminal, void* u) {
            static_cast<Terminal*>(u)->events_.infoChanged();
        }));
    set(GHOSTTY_TERMINAL_OPT_PWD_CHANGED, fnPtr(+[](GhosttyTerminal, void* u) {
            static_cast<Terminal*>(u)->events_.infoChanged();
        }));
    set(GHOSTTY_TERMINAL_OPT_PROGRAM_STATUS,
        fnPtr(+[](GhosttyTerminal, void* u, const GhosttyTerminalProgramStatus* r) {
            static constexpr const char* kinds[] = {"", "permission", "question", "auth"};
            if (r->state < 0 || r->state > GHOSTTY_PROGRAM_STATUS_STATE_CLEAR) return;
            StatusReport s;
            s.state = static_cast<ProgramState>(r->state);
            if (r->kind >= 0 && r->kind < 4) s.kind = kinds[r->kind];
            s.progress = r->progress;
            s.id = view(r->id);
            s.app = cleanText(view(r->app), 60);
            s.title = cleanText(view(r->title), 100);
            s.message = cleanText(view(r->message));
            static_cast<Terminal*>(u)->events_.status(std::move(s));
        }));
    set(GHOSTTY_TERMINAL_OPT_PROGRESS_REPORT,
        fnPtr(+[](GhosttyTerminal, void* u, const GhosttyTerminalProgressReport* r) {
            StatusReport s;
            s.state = r->state == GHOSTTY_TERMINAL_PROGRESS_STATE_REMOVE  ? ProgramState::Clear
                      : r->state == GHOSTTY_TERMINAL_PROGRESS_STATE_ERROR ? ProgramState::Error
                                                                          : ProgramState::Working;
            s.progress = s.state == ProgramState::Working ? r->progress : -1;
            static_cast<Terminal*>(u)->events_.progress(std::move(s));
        }));
    set(GHOSTTY_TERMINAL_OPT_DESKTOP_NOTIFICATION,
        fnPtr(+[](GhosttyTerminal, void* u, const GhosttyTerminalDesktopNotification* n) {
            static_cast<Terminal*>(u)->events_.notify(view(n->title), view(n->body));
        }));
    set(GHOSTTY_TERMINAL_OPT_SEMANTIC_PROMPT,
        fnPtr(+[](GhosttyTerminal, void* u, const GhosttyTerminalSemanticPrompt* e) {
            if (e->kind == GHOSTTY_SEMANTIC_PROMPT_PROMPT_START)
                static_cast<Terminal*>(u)->events_.promptStart();
        }));
    set(GHOSTTY_TERMINAL_OPT_XTVERSION, fnPtr(+[](GhosttyTerminal, void*) -> GhosttyString {
            return str("cerdr " CERDR_VERSION);
        }));
    set(GHOSTTY_TERMINAL_OPT_COLOR_SCHEME,
        fnPtr(+[](GhosttyTerminal, void* u, GhosttyColorScheme* out) -> bool {
            *out = static_cast<Terminal*>(u)->dark_ ? GHOSTTY_COLOR_SCHEME_DARK : GHOSTTY_COLOR_SCHEME_LIGHT;
            return true;
        }));
    set(GHOSTTY_TERMINAL_OPT_SIZE,
        fnPtr(+[](GhosttyTerminal, void* u, GhosttySizeReportSize* out) -> bool {
            const TerminalSize& s = static_cast<Terminal*>(u)->size_;
            *out = {static_cast<uint16_t>(s.rows), static_cast<uint16_t>(s.cols),
                    static_cast<uint32_t>(s.cellWidth), static_cast<uint32_t>(s.cellHeight)};
            return true;
        }));
    // 不应答时，一些程序启动会等到超时
    set(GHOSTTY_TERMINAL_OPT_DEVICE_ATTRIBUTES,
        fnPtr(+[](GhosttyTerminal, void*, GhosttyDeviceAttributes* out) -> bool {
            *out = {};
            out->primary.conformance_level = 62;
            out->primary.features[0] = 22;  // 彩色
            out->primary.features[1] = 52;  // 可以写剪贴板
            out->primary.num_features = 2;
            out->secondary.device_type = 1;
            out->secondary.firmware_version = 10;
            return true;
        }));
    set(GHOSTTY_TERMINAL_OPT_CLIPBOARD_WRITE,
        fnPtr(+[](GhosttyTerminal, void* u, const GhosttyClipboardWrite* w) {
            GhosttyClipboardWriteReply reply{};
            reply.size = sizeof reply;
            reply.result = GHOSTTY_CLIPBOARD_WRITE_RESULT_UNSUPPORTED;
            for (size_t i = 0; i < w->contents_len; ++i) {
                const std::string_view mime = view(w->contents[i].mime);
                if (!mime.empty() && !mime.starts_with("text/plain")) continue;
                static_cast<Terminal*>(u)->events_.clipboard(view(w->contents[i].data));
                reply.result = GHOSTTY_CLIPBOARD_WRITE_RESULT_SUCCESS;
                break;
            }
            w->reply(w, &reply);
        }));
}

Terminal::~Terminal() {
    if (anchor_) ghostty_tracked_grid_ref_free(anchor_);
    ghostty_mouse_event_free(mouseEvent_);
    ghostty_mouse_encoder_free(mouseEncoder_);
    ghostty_key_event_free(keyEvent_);
    ghostty_key_encoder_free(keyEncoder_);
    ghostty_render_state_row_cells_free(cells_);
    ghostty_render_state_row_iterator_free(rowIter_);
    ghostty_render_state_free(render_);
    ghostty_terminal_free(term_);
}

void Terminal::write(std::string_view s) {
    ghostty_terminal_vt_write(term_, reinterpret_cast<const uint8_t*>(s.data()), s.size());
}

void Terminal::resize(TerminalSize s) {
    s.cols = std::clamp(s.cols, 2, 1000);
    s.rows = std::clamp(s.rows, 1, 1000);
    s.cellWidth = std::clamp(s.cellWidth, 1, 1000);
    s.cellHeight = std::clamp(s.cellHeight, 1, 1000);
    if (s == size_) return;
    size_ = s;
    check(ghostty_terminal_resize(term_, static_cast<uint16_t>(s.cols),
                                  static_cast<uint16_t>(s.rows),
                                  static_cast<uint32_t>(s.cellWidth),
                                  static_cast<uint32_t>(s.cellHeight)),
          "terminal_resize");
    rebuildAll_ = true;
}

std::string Terminal::title() const {
    GhosttyString s{};
    ghostty_terminal_get(term_, GHOSTTY_TERMINAL_DATA_TITLE, &s);
    return std::string(view(s));
}

std::string Terminal::cwd() const {
    GhosttyString s{};
    ghostty_terminal_get(term_, GHOSTTY_TERMINAL_DATA_PWD, &s);
    return std::string(view(s));
}

bool Terminal::modeEnabled(GhosttyMode mode) const {
    GhosttyTerminalModeConfig c{mode, false};
    return ghostty_terminal_get(term_, GHOSTTY_TERMINAL_DATA_MODE, &c) == GHOSTTY_SUCCESS &&
           c.value;
}

// ---- 输入 ----

std::string Terminal::encodeKey(const Key& key) {
    const auto it = keyNames().find(key.name);
    ghostty_key_event_set_key(keyEvent_,
                              it == keyNames().end() ? GHOSTTY_KEY_UNIDENTIFIED : it->second);
    ghostty_key_event_set_action(keyEvent_, key.action == "release"  ? GHOSTTY_KEY_ACTION_RELEASE
                                            : key.action == "repeat" ? GHOSTTY_KEY_ACTION_REPEAT
                                                                     : GHOSTTY_KEY_ACTION_PRESS);
    const auto mods = static_cast<GhosttyMods>(key.mods);
    ghostty_key_event_set_mods(keyEvent_, mods);
    // Shift 已经体现在文字里（例如 A、!），不应再作为修饰键上报
    const bool shiftUsed = !key.text.empty() && (mods & GHOSTTY_MODS_SHIFT);
    ghostty_key_event_set_consumed_mods(keyEvent_, shiftUsed ? GHOSTTY_MODS_SHIFT : 0);
    ghostty_key_event_set_composing(keyEvent_, false);
    ghostty_key_event_set_utf8(keyEvent_, key.text.data(), key.text.size());
    ghostty_key_event_set_unshifted_codepoint(keyEvent_, key.base);
    ghostty_key_encoder_setopt_from_terminal(keyEncoder_, term_);

    std::string buf(64 + key.text.size() * 4, '\0');
    std::size_t n = 0;
    GhosttyResult r =
        ghostty_key_encoder_encode(keyEncoder_, keyEvent_, buf.data(), buf.size(), &n);
    if (r == GHOSTTY_OUT_OF_SPACE) {
        buf.resize(n);
        r = ghostty_key_encoder_encode(keyEncoder_, keyEvent_, buf.data(), buf.size(), &n);
    }
    ghostty_key_event_set_utf8(keyEvent_, nullptr, 0);  // 不保留指向 key.text 的指针
    if (r != GHOSTTY_SUCCESS) return {};
    buf.resize(n);
    return buf;
}

std::string Terminal::encodePaste(std::string text) {
    if (text.empty()) return {};
    std::string buf(text.size() + 32, '\0');
    std::size_t n = 0;
    if (ghostty_paste_encode(text.data(), text.size(), modeEnabled(GHOSTTY_MODE_BRACKETED_PASTE),
                             buf.data(), buf.size(), &n) != GHOSTTY_SUCCESS)
        return {};
    buf.resize(n);
    return buf;
}

std::string Terminal::encodeFocus(bool focused) {
    if (!modeEnabled(GHOSTTY_MODE_FOCUS_EVENT)) return {};
    char buf[16];
    std::size_t n = 0;
    if (ghostty_focus_encode(focused ? GHOSTTY_FOCUS_GAINED : GHOSTTY_FOCUS_LOST, buf, sizeof buf,
                             &n) != GHOSTTY_SUCCESS)
        return {};
    return {buf, n};
}

std::string Terminal::encodeMouse(const std::string& action, int button, int mods, double x,
                                  double y) {
    ghostty_mouse_encoder_setopt_from_terminal(mouseEncoder_, term_);
    GhosttyMouseEncoderSize s{};
    s.size = sizeof s;
    s.cell_width = static_cast<uint32_t>(size_.cellWidth);
    s.cell_height = static_cast<uint32_t>(size_.cellHeight);
    s.screen_width = static_cast<uint32_t>(size_.cellWidth * size_.cols);
    s.screen_height = static_cast<uint32_t>(size_.cellHeight * size_.rows);
    ghostty_mouse_encoder_setopt(mouseEncoder_, GHOSTTY_MOUSE_ENCODER_OPT_SIZE, &s);

    const bool wheel = button >= GHOSTTY_MOUSE_BUTTON_FOUR && button <= GHOSTTY_MOUSE_BUTTON_SEVEN;
    if (!wheel && button > 0 && button < 31) {
        if (action == "press") buttonsDown_ |= 1 << button;
        if (action == "release") buttonsDown_ &= ~(1 << button);
    }
    const bool any = buttonsDown_ != 0;
    ghostty_mouse_encoder_setopt(mouseEncoder_, GHOSTTY_MOUSE_ENCODER_OPT_ANY_BUTTON_PRESSED, &any);
    const bool track = true;  // 同一格内的移动只上报一次
    ghostty_mouse_encoder_setopt(mouseEncoder_, GHOSTTY_MOUSE_ENCODER_OPT_TRACK_LAST_CELL, &track);

    ghostty_mouse_event_set_action(mouseEvent_, action == "release" ? GHOSTTY_MOUSE_ACTION_RELEASE
                                                : action == "move"  ? GHOSTTY_MOUSE_ACTION_MOTION
                                                                    : GHOSTTY_MOUSE_ACTION_PRESS);
    if (button > 0)
        ghostty_mouse_event_set_button(mouseEvent_, static_cast<GhosttyMouseButton>(button));
    else
        ghostty_mouse_event_clear_button(mouseEvent_);
    ghostty_mouse_event_set_mods(mouseEvent_, static_cast<GhosttyMods>(mods));
    ghostty_mouse_event_set_position(mouseEvent_, {static_cast<float>(x * size_.cellWidth),
                                                   static_cast<float>(y * size_.cellHeight)});
    char buf[64];
    std::size_t n = 0;
    if (ghostty_mouse_encoder_encode(mouseEncoder_, mouseEvent_, buf, sizeof buf, &n) !=
        GHOSTTY_SUCCESS)
        return {};
    return {buf, n};
}

std::string Terminal::wheel(int lines, int mods, double x, double y) {
    lines = std::clamp(lines, -200, 200);
    if (lines == 0) return {};
    std::string out;
    bool tracking = false;
    ghostty_terminal_get(term_, GHOSTTY_TERMINAL_DATA_MOUSE_TRACKING, &tracking);
    if (tracking && !(mods & GHOSTTY_MODS_SHIFT)) {
        const int button = lines < 0 ? GHOSTTY_MOUSE_BUTTON_FOUR : GHOSTTY_MOUSE_BUTTON_FIVE;
        for (int i = std::abs(lines); i > 0; --i) out += encodeMouse("press", button, mods, x, y);
        return out;
    }
    GhosttyTerminalScreen screen = GHOSTTY_TERMINAL_SCREEN_PRIMARY;
    ghostty_terminal_get(term_, GHOSTTY_TERMINAL_DATA_ACTIVE_SCREEN, &screen);
    if (screen == GHOSTTY_TERMINAL_SCREEN_ALTERNATE) {
        // 全屏程序没有历史输出，滚轮按方向键处理，less、man 等可以直接滚动
        if (modeEnabled(GHOSTTY_MODE_ALT_SCROLL)) {
            const Key key{lines < 0 ? "arrow_up" : "arrow_down", "", "press", 0, 0};
            for (int i = std::abs(lines); i > 0; --i) out += encodeKey(key);
        }
        return out;
    }
    scroll(lines);
    return out;
}

void Terminal::scroll(int lines) {
    GhosttyTerminalScrollViewport v{};
    v.tag = GHOSTTY_SCROLL_VIEWPORT_DELTA;
    v.value.delta = lines;
    ghostty_terminal_scroll_viewport(term_, v);
}

void Terminal::scrollTo(int row) {
    GhosttyTerminalScrollViewport v{};
    v.tag = GHOSTTY_SCROLL_VIEWPORT_ROW;
    v.value.row = static_cast<std::size_t>(std::max(0, row));
    ghostty_terminal_scroll_viewport(term_, v);
}

void Terminal::scrollToBottom() {
    GhosttyTerminalScrollViewport v{};
    v.tag = GHOSTTY_SCROLL_VIEWPORT_BOTTOM;
    ghostty_terminal_scroll_viewport(term_, v);
}

// ---- 选取 ----

std::optional<GhosttyGridRef> Terminal::refAt(int x, int y) const {
    GhosttyPoint p{};
    p.tag = GHOSTTY_POINT_TAG_VIEWPORT;
    p.value.coordinate.x = static_cast<uint16_t>(std::clamp(x, 0, size_.cols - 1));
    p.value.coordinate.y = static_cast<uint32_t>(std::clamp(y, 0, size_.rows - 1));
    GhosttyGridRef ref = GHOSTTY_INIT_SIZED(GhosttyGridRef);
    if (ghostty_terminal_grid_ref(term_, p, &ref) != GHOSTTY_SUCCESS) return {};
    return ref;
}

// 按选取方式扩展到整个词或整行；空白处没有词，只取这一格
GhosttySelection Terminal::unitAt(const GhosttyGridRef& ref) const {
    GhosttySelection s = GHOSTTY_INIT_SIZED(GhosttySelection);
    if (kind_ == SelectKind::Word) {
        auto o = GHOSTTY_INIT_SIZED(GhosttyTerminalSelectWordOptions);
        o.ref = ref;
        if (ghostty_terminal_select_word(term_, &o, &s) == GHOSTTY_SUCCESS) return s;
    } else if (kind_ == SelectKind::Line) {
        auto o = GHOSTTY_INIT_SIZED(GhosttyTerminalSelectLineOptions);
        o.ref = ref;
        if (ghostty_terminal_select_line(term_, &o, &s) == GHOSTTY_SUCCESS) return s;
    }
    s = GHOSTTY_INIT_SIZED(GhosttySelection);
    s.start = s.end = ref;
    return s;
}

void Terminal::setSelection(const GhosttySelection* s) {
    ghostty_terminal_set(term_, GHOSTTY_TERMINAL_OPT_SELECTION, s);
    rebuildAll_ = true;
}

void Terminal::selectClear() {
    if (anchor_) ghostty_tracked_grid_ref_free(anchor_);
    anchor_ = nullptr;
    setSelection(nullptr);
}

void Terminal::selectStart(SelectKind kind, int x, int y) {
    selectClear();
    kind_ = kind;
    GhosttyPoint p{};
    p.tag = GHOSTTY_POINT_TAG_VIEWPORT;
    p.value.coordinate.x = static_cast<uint16_t>(std::clamp(x, 0, size_.cols - 1));
    p.value.coordinate.y = static_cast<uint32_t>(std::clamp(y, 0, size_.rows - 1));
    // 记住起点所在的格，之后有新输出或滚动时仍指向同一处文字
    if (ghostty_terminal_grid_ref_track(term_, p, &anchor_) != GHOSTTY_SUCCESS) {
        anchor_ = nullptr;
        return;
    }
    if (kind == SelectKind::Char) return;  // 单击不选中，拖动后才开始
    if (const auto ref = refAt(x, y)) {
        const GhosttySelection s = unitAt(*ref);
        setSelection(&s);
    }
}

void Terminal::selectExtend(int x, int y) {
    if (!anchor_) return;
    GhosttyGridRef from = GHOSTTY_INIT_SIZED(GhosttyGridRef);
    const auto to = refAt(x, y);
    if (!to || ghostty_tracked_grid_ref_snapshot(anchor_, &from) != GHOSTTY_SUCCESS) return;
    GhosttyPointCoordinate a{}, b{};
    if (ghostty_terminal_point_from_grid_ref(term_, &from, GHOSTTY_POINT_TAG_SCREEN, &a) !=
            GHOSTTY_SUCCESS ||
        ghostty_terminal_point_from_grid_ref(term_, &*to, GHOSTTY_POINT_TAG_SCREEN, &b) !=
            GHOSTTY_SUCCESS)
        return;
    const bool backwards = b.y < a.y || (b.y == a.y && b.x < a.x);
    const GhosttySelection first = unitAt(backwards ? *to : from);
    const GhosttySelection last = unitAt(backwards ? from : *to);
    GhosttySelection s = GHOSTTY_INIT_SIZED(GhosttySelection);
    s.start = first.start;
    s.end = last.end;
    setSelection(&s);
}

void Terminal::selectAll() {
    GhosttySelection s = GHOSTTY_INIT_SIZED(GhosttySelection);
    if (ghostty_terminal_select_all(term_, &s) == GHOSTTY_SUCCESS) setSelection(&s);
}

std::string Terminal::format(const GhosttySelection* selection) const {
    auto o = GHOSTTY_INIT_SIZED(GhosttyTerminalSelectionFormatOptions);
    o.emit = GHOSTTY_FORMATTER_FORMAT_PLAIN;
    o.unwrap = true;
    o.trim = true;
    o.selection = selection;
    uint8_t* p = nullptr;
    std::size_t n = 0;
    if (ghostty_terminal_selection_format_alloc(term_, nullptr, o, &p, &n) != GHOSTTY_SUCCESS)
        return {};
    std::string text(reinterpret_cast<const char*>(p), n);
    ghostty_free(nullptr, p, n);
    return text;
}

std::string Terminal::selectedText() { return format(nullptr); }

std::string Terminal::allText() {
    GhosttySelection s = GHOSTTY_INIT_SIZED(GhosttySelection);
    if (ghostty_terminal_select_all(term_, &s) != GHOSTTY_SUCCESS) return {};
    return format(&s);
}

// ---- 画面 ----

std::string Terminal::setColors(const TerminalColors& c) {
    const auto set = [this](GhosttyTerminalOption o, const void* v) { check(ghostty_terminal_set(term_, o, v), "set_color"); };
    const GhosttyColorRgb text = colorOf(c.text), background = colorOf(c.background), cursor = colorOf(c.cursor);
    set(GHOSTTY_TERMINAL_OPT_COLOR_FOREGROUND, &text);
    set(GHOSTTY_TERMINAL_OPT_COLOR_BACKGROUND, &background);
    set(GHOSTTY_TERMINAL_OPT_COLOR_CURSOR, c.cursor >= 0 ? &cursor : nullptr);
    GhosttyColorRgb palette[256];
    ghostty_color_palette_default(palette);
    for (std::size_t i = 0; i < c.palette.size() && i < 16; ++i) palette[i] = colorOf(c.palette[i]);
    set(GHOSTTY_TERMINAL_OPT_COLOR_PALETTE, palette);
    rebuildAll_ = true;
    if (std::exchange(dark_, c.dark) == c.dark || !modeEnabled(GHOSTTY_MODE_COLOR_SCHEME_REPORT)) return {};
    char report[32];
    size_t n = 0;
    check(ghostty_color_scheme_report_encode(dark_ ? GHOSTTY_COLOR_SCHEME_DARK : GHOSTTY_COLOR_SCHEME_LIGHT, report,
                                             sizeof report, &n), "color_scheme_report");
    return {report, n};
}

bool Terminal::refresh() {
    check(ghostty_render_state_update(render_, term_), "render_state_update");
    GhosttyRenderStateDirty dirty = GHOSTTY_RENDER_STATE_DIRTY_FULL;
    ghostty_render_state_get(render_, GHOSTTY_RENDER_STATE_DATA_DIRTY, &dirty);

    bool changed = false;
    if (static_cast<int>(lines_.size()) != size_.rows) {
        lines_.assign(static_cast<std::size_t>(size_.rows), {});
        rebuildAll_ = true;
    }
    if (rebuildAll_ || dirty != GHOSTTY_RENDER_STATE_DIRTY_FALSE) {
        check(ghostty_render_state_get(render_, GHOSTTY_RENDER_STATE_DATA_ROW_ITERATOR, &rowIter_),
              "row_iterator");
        const bool all = rebuildAll_ || dirty == GHOSTTY_RENDER_STATE_DIRTY_FULL;
        const std::uint64_t next = version_ + 1;
        uint16_t y = 0;
        for (int i = 0;; ++i) {
            if (all) {
                if (!ghostty_render_state_row_iterator_next(rowIter_)) break;
                y = static_cast<uint16_t>(i);
            } else if (!ghostty_render_state_row_iterator_next_dirty(rowIter_, &y)) {
                break;
            }
            if (y >= lines_.size()) break;
            std::string json = buildLine(y);
            // 重画但内容相同的行不必发送
            if (json != lines_[y].json) {
                lines_[y] = {next, std::move(json)};
                changed = true;
            }
        }
        if (changed) version_ = next;
        ghostty_render_state_clean(render_);
        rebuildAll_ = false;
    }
    if (std::string head = buildHead(); head != head_) {
        head_ = std::move(head);
        ++headVersion_;
        changed = true;
    }
    return changed;
}

std::string Terminal::buildLine(int y) {
    struct Run {
        int x = 0, cw = 1, end = 0;
        std::string text;
        int fg = -1, bg = -1;
        std::uint32_t attr = 0;
        bool visibleBlank() const {  // 空格也需要画出来：有底色或线条
            constexpr std::uint32_t lines =
                Attr::Inverse | Attr::Strike | Attr::Overline | (7u << Attr::UnderlineShift);
            return bg >= 0 || (attr & lines);
        }
    };
    std::string out = "[" + std::to_string(y) + ",[";
    Run run;
    bool active = false, first = true;
    const auto flush = [&] {
        if (!active) return;
        active = false;
        if (!run.visibleBlank()) {
            const auto last = run.text.find_last_not_of(' ');
            if (last == std::string::npos) return;
            run.text.resize(last + 1);
        }
        if (!first) out += ',';
        first = false;
        out += '[' + std::to_string(run.x) + ',' + std::to_string(run.cw) + ",\"";
        appendEscaped(out, run.text);
        out += "\"," + std::to_string(run.fg) + ',' + std::to_string(run.bg) + ',' +
               std::to_string(run.attr) + ']';
    };

    if (ghostty_render_state_row_get(rowIter_, GHOSTTY_RENDER_STATE_ROW_DATA_CELLS, &cells_) ==
        GHOSTTY_SUCCESS) {
        std::string big;
        for (int x = 0; ghostty_render_state_row_cells_next(cells_); ++x) {
            GhosttyCell raw = 0;
            ghostty_render_state_row_cells_get(cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_RAW,
                                               &raw);
            GhosttyCellWide wide = GHOSTTY_CELL_WIDE_NARROW;
            ghostty_cell_get(raw, GHOSTTY_CELL_DATA_WIDE, &wide);
            if (wide == GHOSTTY_CELL_WIDE_SPACER_TAIL) continue;  // 宽字符的后半格

            Run cell;
            cell.x = x;
            cell.cw = wide == GHOSTTY_CELL_WIDE_WIDE ? 2 : 1;
            cell.end = x + cell.cw;
            GhosttyColorRgb c{};
            if (ghostty_render_state_row_cells_get(
                    cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_BG_COLOR, &c) == GHOSTTY_SUCCESS)
                cell.bg = rgb(c);
            bool styled = false;
            ghostty_render_state_row_cells_get(
                cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_HAS_STYLING, &styled);
            if (styled) {
                if (ghostty_render_state_row_cells_get(
                        cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_FG_COLOR, &c) ==
                    GHOSTTY_SUCCESS)
                    cell.fg = rgb(c);
                GhosttyStyle st = GHOSTTY_INIT_SIZED(GhosttyStyle);
                ghostty_render_state_row_cells_get(
                    cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_STYLE, &st);
                cell.attr = (st.bold ? Attr::Bold : 0u) | (st.italic ? Attr::Italic : 0u) |
                            (st.faint ? Attr::Faint : 0u) | (st.inverse ? Attr::Inverse : 0u) |
                            (st.invisible ? Attr::Invisible : 0u) |
                            (st.strikethrough ? Attr::Strike : 0u) |
                            (st.overline ? Attr::Overline : 0u) | (st.blink ? Attr::Blink : 0u) |
                            static_cast<std::uint32_t>(st.underline & 7) << Attr::UnderlineShift;
            }
            uint32_t points = 0;
            ghostty_render_state_row_cells_get(
                cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_GRAPHEMES_LEN, &points);
            if (points > 0) {
                uint8_t small[64];
                GhosttyBuffer b{small, sizeof small, 0};
                GhosttyResult r = ghostty_render_state_row_cells_get(
                    cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_GRAPHEMES_UTF8, &b);
                if (r == GHOSTTY_OUT_OF_SPACE) {
                    big.resize(b.len);
                    b = {reinterpret_cast<uint8_t*>(big.data()), big.size(), 0};
                    r = ghostty_render_state_row_cells_get(
                        cells_, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_GRAPHEMES_UTF8, &b);
                }
                if (r == GHOSTTY_SUCCESS)
                    cell.text.assign(reinterpret_cast<const char*>(b.ptr), b.len);
                if (points > 1) cell.attr |= Attr::Cluster;
            }
            const bool blank = cell.text.empty();
            if (blank) cell.text = " ";

            const bool joins = active && run.end == x && run.cw == cell.cw &&
                               !((run.attr | cell.attr) & Attr::Cluster) && run.bg == cell.bg;
            const bool same = run.fg == cell.fg && run.attr == cell.attr;
            // 普通空白不论文字颜色，都可以接在前一段后面，减少分段
            const bool plainGap = blank && !cell.visibleBlank() && !run.visibleBlank();
            if (joins && (same || plainGap)) {
                run.text += cell.text;
                run.end = cell.end;
                continue;
            }
            flush();
            if (blank && !cell.visibleBlank()) continue;
            run = std::move(cell);
            active = true;
        }
        flush();
    }
    out += ']';
    GhosttyRenderStateRowSelection sel = GHOSTTY_INIT_SIZED(GhosttyRenderStateRowSelection);
    if (ghostty_render_state_row_get(rowIter_, GHOSTTY_RENDER_STATE_ROW_DATA_SELECTION, &sel) ==
        GHOSTTY_SUCCESS)
        out += ",[" + std::to_string(sel.start_x) + ',' + std::to_string(sel.end_x) + ']';
    out += ']';
    return out;
}

std::string Terminal::buildHead() {
    auto colors = GHOSTTY_INIT_SIZED(GhosttyRenderStateColors);
    ghostty_render_state_get(render_, GHOSTTY_RENDER_STATE_DATA_COLORS, &colors);
    auto cur = GHOSTTY_INIT_SIZED(GhosttyRenderStateCursor);
    ghostty_render_state_get(render_, GHOSTTY_RENDER_STATE_DATA_CURSOR, &cur);
    bool mouse = false;
    ghostty_terminal_get(term_, GHOSTTY_TERMINAL_DATA_MOUSE_TRACKING, &mouse);
    GhosttyTerminalScrollbar bar{};
    ghostty_terminal_get(term_, GHOSTTY_TERMINAL_DATA_SCROLLBAR, &bar);

    std::string h = "\"cols\":" + std::to_string(size_.cols) +
                    ",\"rows\":" + std::to_string(size_.rows) +
                    ",\"fg\":" + std::to_string(rgb(colors.foreground)) +
                    ",\"bg\":" + std::to_string(rgb(colors.background)) +
                    ",\"mouse\":" + (mouse ? "true" : "false") + ",\"scroll\":[" +
                    std::to_string(bar.total) + ',' + std::to_string(bar.offset) + ',' +
                    std::to_string(bar.len) + ']';
    // 光标隐藏时也给出位置，输入法的候选框需要它
    if (cur.viewport_has_value) {
        const char* style = "block";
        if (cur.visual_style == GHOSTTY_RENDER_STATE_CURSOR_VISUAL_STYLE_BAR) style = "bar";
        if (cur.visual_style == GHOSTTY_RENDER_STATE_CURSOR_VISUAL_STYLE_UNDERLINE)
            style = "underline";
        if (cur.visual_style == GHOSTTY_RENDER_STATE_CURSOR_VISUAL_STYLE_BLOCK_HOLLOW)
            style = "hollow";
        const int x = cur.viewport_x - (cur.wide_tail ? 1 : 0);
        h += ",\"cursor\":{\"x\":" + std::to_string(x) + ",\"y\":" +
             std::to_string(cur.viewport_y) + ",\"visible\":" +
             (cur.visible ? "true" : "false") + ",\"style\":\"" + style + "\",\"blink\":" +
             (cur.blinking ? "true" : "false") +
             (colors.cursor_has_value ? ",\"color\":" + std::to_string(rgb(colors.cursor)) : "") +
             '}';
    } else {
        h += ",\"cursor\":null";
    }
    return h;
}

}  // namespace cerdr
