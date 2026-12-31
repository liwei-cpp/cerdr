// 后台程序和命令行给人看的文字换成译文，译文在 i18n/programs，规则见 docs/translation.md。
// 写成完整的一句，变化的部分用 {} 填入：say("没有安装 {}", name)。写给日志看的不用。各个线程都可以使用。
#pragma once
#include <format>
#include <string>
#include <string_view>

namespace cerdr {

// 开始时调用，窗口换了语言时再调用。没有调用过时用原文
void setLanguage(const std::string& language);
std::string currentLanguage();

// 没有要填入的内容，或者文字写在表中。表中的写作 later("…")，这样检查译文时能找到它
std::string sayText(std::string_view text);
constexpr const char* later(const char* text) { return text; }

std::string sayWith(std::string_view text, std::format_args values);

template <class... Values>
std::string say(std::format_string<const Values&...> text, const Values&... values) {
    if constexpr (sizeof...(Values) == 0) return sayText(text.get());
    else return sayWith(text.get(), std::make_format_args(values...));
}

}  // namespace cerdr
