#include "common/language.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

#include "common/paths.h"

namespace cerdr {
namespace {

// 从 zh_CN.UTF-8、en-US、zh_CN:en 这样的写法取得语言的编号。C 和 POSIX 是没有选择语言
std::string codeOf(std::string_view written) {
    std::string code(written.substr(0, written.find_first_of("_-.@:")));
    std::ranges::transform(code, code.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return isLanguage(code) ? code : "";
}

}  // namespace

bool isLanguage(std::string_view code) {
    return code.size() >= 2 && code.size() <= 3 && std::ranges::all_of(code, [](char c) { return c >= 'a' && c <= 'z'; });
}

std::string interfaceLanguage() {
    std::ifstream in(configDir() + "/settings.json");
    if (const auto j = nlohmann::json::parse(in, nullptr, false, true); j.is_object())
        if (const auto it = j.find("language"); it != j.end() && it->is_string())
            if (const std::string code = codeOf(it->get<std::string>()); !code.empty()) return code;
    for (const char* name : {"LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"})
        if (const char* v = std::getenv(name); v && *v) {
            const std::string code = codeOf(v);
            return code.empty() ? "en" : code;
        }
    return "en";
}

std::vector<std::string> translationsFor(const std::string& language) {
    // 现在的 mod 大多用中文写，有英文译文时也不能让中文用户看到英文
    if (language == "zh" || language == "en") return {language};
    return {"en", language};
}

std::string inLanguage(const std::string& folder, const std::string& name, const std::string& language) {
    std::string found = folder + "/" + name;
    std::error_code ec;
    for (const std::string& one : translationsFor(language))
        if (const std::string file = folder + "/" + one + "/" + name; std::filesystem::exists(file, ec)) found = file;
    return found;
}

}  // namespace cerdr
