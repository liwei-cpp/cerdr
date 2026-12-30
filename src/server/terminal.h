// 一个终端的内容：解析输出、编码输入、选取文字，并把画面变成协议中的行。
// 不涉及进程和网络，因此可以单独测试。
#pragma once
#include <ghostty/vt.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "server/status.h"

namespace cerdr {

struct TerminalSize {
    int cols = 80, rows = 24;
    int cellWidth = 8, cellHeight = 16;  // 像素，供查询窗口大小的程序使用
    bool operator==(const TerminalSize&) const = default;
};

// 颜色都是 0xRRGGBB
struct TerminalColors {
    int text = 0, background = 0;
    int cursor = -1;           // -1 表示与文字相同
    std::vector<int> palette;  // 程序使用的 16 种颜色，为空时用终端库自带的
    bool dark = true;          // 背景是深色的，有的程序会询问
};

class Terminal {
public:
    struct Events {
        std::function<void(std::string_view)> reply;  // 终端对程序查询的应答，写回程序
        std::function<void()> infoChanged;            // 标题或当前目录变化
        std::function<void()> bell;
        std::function<void(std::string_view)> clipboard;
        std::function<void(StatusReport)> status;
        std::function<void(StatusReport)> progress;  // 旧式的进度条报告（OSC 9;4）
        std::function<void(std::string_view title, std::string_view body)> notify;
        std::function<void()> promptStart;  // shell 重新显示提示符
    };
    // 画面中的一行，json 是协议里的 [行号, 文字段, 选取范围]
    struct Line {
        std::uint64_t version = 0;
        std::string json;
    };

    Terminal(TerminalSize size, Events events);
    ~Terminal();
    Terminal(const Terminal&) = delete;
    Terminal& operator=(const Terminal&) = delete;

    void write(std::string_view output);
    void resize(TerminalSize size);
    const TerminalSize& size() const { return size_; }
    // 换用另一组颜色，已经显示的内容也随之变化。返回要写给程序的字节：有的程序要求在深色和浅色之间变化时通知它
    std::string setColors(const TerminalColors& colors);
    std::string title() const;
    std::string cwd() const;
    bool modeEnabled(GhosttyMode mode) const;

    // 以下返回要写给程序的字节，可能为空
    struct Key {
        std::string name, text, action;
        int mods = 0;
        std::uint32_t base = 0;  // 不按 Shift 时的字符
    };
    std::string encodeKey(const Key& key);
    std::string encodePaste(std::string text);
    std::string encodeFocus(bool focused);
    // 坐标以格为单位，可以有小数
    std::string encodeMouse(const std::string& action, int button, int mods, double x, double y);
    // 正数向下。根据终端当前的模式，发送给程序或滚动历史输出
    std::string wheel(int lines, int mods, double x, double y);
    void scroll(int lines);
    void scrollTo(int row);  // 历史输出的第几行显示在最上面
    void scrollToBottom();

    enum class SelectKind { Char, Word, Line };
    void selectStart(SelectKind kind, int x, int y);
    void selectExtend(int x, int y);
    void selectAll();
    void selectClear();
    std::string selectedText();
    std::string allText();

    // 更新画面缓存，返回是否有变化
    bool refresh();
    std::uint64_t version() const { return version_; }
    std::uint64_t headVersion() const { return headVersion_; }
    // 除各行以外的画面信息：尺寸、颜色、光标等，不含外层大括号
    const std::string& head() const { return head_; }
    const std::vector<Line>& lines() const { return lines_; }

private:
    std::optional<GhosttyGridRef> refAt(int x, int y) const;
    GhosttySelection unitAt(const GhosttyGridRef& ref) const;
    void setSelection(const GhosttySelection* selection);
    std::string format(const GhosttySelection* selection) const;
    std::string buildLine(int y);
    std::string buildHead();

    TerminalSize size_;
    Events events_;
    GhosttyTerminal term_ = nullptr;
    GhosttyRenderState render_ = nullptr;
    GhosttyRenderStateRowIterator rowIter_ = nullptr;
    GhosttyRenderStateRowCells cells_ = nullptr;
    GhosttyKeyEncoder keyEncoder_ = nullptr;
    GhosttyKeyEvent keyEvent_ = nullptr;
    GhosttyMouseEncoder mouseEncoder_ = nullptr;
    GhosttyMouseEvent mouseEvent_ = nullptr;
    GhosttyTrackedGridRef anchor_ = nullptr;
    SelectKind kind_ = SelectKind::Char;
    bool rebuildAll_ = true, dark_ = true;
    int buttonsDown_ = 0;
    std::uint64_t version_ = 0, headVersion_ = 0;
    std::string head_;
    std::vector<Line> lines_;
};

}  // namespace cerdr
