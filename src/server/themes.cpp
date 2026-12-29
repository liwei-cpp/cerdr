#include "server/themes.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>

namespace cerdr {
namespace {

struct Color {
    int r = 0, g = 0, b = 0, a = 255;
};

int hex(char c) { return c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10; }

Color parse(const std::string& s) {
    if (!isColor(s)) return {};
    if (s.size() == 4) return {hex(s[1]) * 17, hex(s[2]) * 17, hex(s[3]) * 17};
    const auto at = [&](std::size_t i) { return hex(s[i]) * 16 + hex(s[i + 1]); };
    return {at(1), at(3), at(5), s.size() == 9 ? at(7) : 255};
}

std::string write(Color c) {
    char s[10];
    std::snprintf(s, sizeof s, c.a == 255 ? "#%02x%02x%02x" : "#%02x%02x%02x%02x", c.r, c.g, c.b, c.a);
    return s;
}

// 从 a 向 b 走 part（0 到 1）
Color mix(Color a, Color b, double part) {
    const auto one = [&](int x, int y) { return static_cast<int>(std::lround(x + (y - x) * part)); };
    return {one(a.r, b.r), one(a.g, b.g), one(a.b, b.b)};
}

bool isDark(Color c) { return c.r * 299 + c.g * 587 + c.b * 114 < 128 * 1000; }

int number(Color c) { return c.r << 16 | c.g << 8 | c.b; }

constexpr const char* kBackground = "#1e1e1e";

bool darkIn(const Json& theme) { return isDark(parse(text(theme, "background", kBackground))); }

}  // namespace

bool isColor(const std::string& s) {
    return (s.size() == 4 || s.size() == 7 || s.size() == 9) && s[0] == '#' &&
           std::all_of(s.begin() + 1, s.end(), [](unsigned char c) { return std::isxdigit(c); });
}

Json changedTheme(Json below, const Json& over) {
    const auto main = {"background", "text", "accent"}, others = {"terminalColors", "terminalFont", "terminalFontSize", "fontSize", "gap", "radius"};
    if (std::ranges::any_of(main, [&](const char* name) { return over.contains(name); })) {
        Json kept = Json::object();
        for (const auto& names : {main, others})
            for (const char* name : names)
                if (below.contains(name)) kept[name] = below[name];
        // 从深色改成浅色时，原来的文字会看不见
        if (over.contains("background") && darkIn(over) != darkIn(below)) {
            kept.erase("text");
            kept.erase("terminalColors");
        }
        below = std::move(kept);
    }
    below.update(over);
    below.erase("base");
    return below;
}

Json completeTheme(const Json& given) {
    Json all = given;
    const Color back = parse(text(given, "background", kBackground));
    const bool dark = isDark(back);
    // 没有写时用 standard，返回最后使用的
    const auto color = [&](const char* name, Color standard) {
        const std::string written = text(given, name);
        const Color c = written.empty() ? standard : parse(written);
        all[name] = write(c);
        return c;
    };
    const auto either = [&](const char* onDark, const char* onLight) { return parse(dark ? onDark : onLight); };
    color("background", back);
    const Color front = color("text", either("#d4d4d4", "#24292f")), accent = color("accent", either("#4a90c2", "#1f6fb5"));

    // 背景透明时，面板的底色同样透明，其余的都不透明
    Color side = mix(back, front, 0.04);
    side.a = back.a;
    side = color("sidebar", side);
    side.a = 255;
    color("popup", side);
    color("canvas", mix(back, {}, dark ? 0.35 : 0.08));
    color("input", mix(back, front, 0.07));
    color("hover", mix(back, front, 0.08));
    color("raised", mix(back, front, 0.115));
    color("border", mix(back, front, 0.155));
    color("selected", mix(back, front, 0.16));
    color("scrollbar", either("#a0a0a080", "#60606080"));
    color("textStrong", either("#ffffff", "#000000"));
    color("textDim", mix(back, front, dark ? 0.63 : 0.75));
    color("icon", mix(back, front, 0.93));

    color("working", either("#5b9dd9", "#1f6fb5"));
    const Color waiting = color("waiting", either("#e5a03c", "#a86200"));
    const Color done = color("done", either("#6cbf6c", "#2e7d32")), error = color("error", either("#e06060", "#c62828"));
    color("textNote", mix(front, waiting, 0.5));

    color("accentBackground", mix(back, accent, dark ? 0.4 : 0.28));
    color("noticeBackground", mix(back, accent, dark ? 0.25 : 0.15));
    color("warningBackground", mix(back, waiting, dark ? 0.4 : 0.3));
    color("addedBackground", mix(back, done, 0.17));
    color("removedBackground", mix(back, error, 0.17));

    const Color screen = color("terminalBackground", back);
    color("terminalText", front);
    color("terminalSelection", mix(screen, accent, dark ? 0.5 : 0.3));
    if (all.contains("terminalCursor")) color("terminalCursor", front);
    // 自带的 16 种适合深色背景，其中的黄色和白色在浅色背景上看不清
    if (!isDark(screen) && !all.contains("terminalColors"))
        all["terminalColors"] = {"#24292f", "#c62828", "#2e7d32", "#8a6100", "#1f6fb5", "#9c27b0", "#00798c", "#6a737d",
                                 "#57606a", "#d73a49", "#388e3c", "#a87400", "#2f80d0", "#b04ac4", "#0090a5", "#737c86"};

    all["terminalFont"] = text(given, "terminalFont", "monospace");
    all["terminalFontSize"] = std::clamp(real(given, "terminalFontSize", 11), 5.0, 72.0);
    all["fontSize"] = std::clamp(num(given, "fontSize", 14), 10, 18);
    all["gap"] = std::clamp(num(given, "gap", 0), 0, 40);
    all["radius"] = std::clamp(num(given, "radius", 0), 0, 40);
    all["dark"] = dark;
    return all;
}

TerminalColors terminalColorsOf(const Json& theme) {
    const Color back = parse(text(theme, "terminalBackground"));
    TerminalColors c;
    c.text = number(parse(text(theme, "terminalText")));
    c.background = number(back);
    if (theme.contains("terminalCursor")) c.cursor = number(parse(text(theme, "terminalCursor")));
    if (const auto it = theme.find("terminalColors"); it != theme.end() && it->is_array())
        for (const Json& one : *it) c.palette.push_back(number(parse(one.is_string() ? one.get<std::string>() : "")));
    c.dark = isDark(back);
    return c;
}

}  // namespace cerdr
