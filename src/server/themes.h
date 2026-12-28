// 主题：窗口和终端的颜色、字体。没有写的颜色由背景、文字和强调色推算。
// 从哪里读取、谁优先由 catalog_files 处理，见 docs/mod-design.md 第 5 节“主题”。
#pragma once
#include "server/json.h"
#include "server/terminal.h"

namespace cerdr {

// 写作 #rgb、#rrggbb 或者带透明度的 #rrggbbaa
bool isColor(const std::string& written);

// 在 below 的基础上改成 over 写的。over 改了背景、文字或强调色时，below 中由它们决定的颜色不再使用
Json changedTheme(Json below, const Json& over);

// 补上没有写的，得到窗口使用的全部颜色和字体。另有 dark，说明背景是不是深色的
Json completeTheme(const Json& written);

// 其中终端使用的颜色。写错的当作黑色
TerminalColors terminalColorsOf(const Json& theme);

}  // namespace cerdr
