// 界面使用哪种语言，规则见 docs/translation.md。窗口、后台程序和命令行都用这里的。
#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace cerdr {

// 语言的编号，例如 "zh"、"en"：用户的 settings.json 中的 language，没有写时跟随系统
std::string interfaceLanguage();
// 能不能用作语言的编号，它也是翻译文件的名称
bool isLanguage(std::string_view code);
// 依次读取的翻译文件的名称，后面的优先，都没有时用原文
std::vector<std::string> translationsFor(const std::string& language);
// 很长的说明每种语言一份：folder 中的 name 是原文，译文在以语言命名的目录里。返回应当使用的文件或目录
std::string inLanguage(const std::string& folder, const std::string& name, const std::string& language);

}  // namespace cerdr
