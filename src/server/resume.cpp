#include "server/resume.h"

#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <string_view>

#include "common/say.h"

namespace cerdr {
namespace {

constexpr std::size_t kMostWords = 64, kLongest = 4096;

bool only(std::string_view word, std::string_view marks) {
    return !word.empty() && std::ranges::all_of(word, [&](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || marks.contains(c);
    });
}

Json wordsFrom(const Json& given) {
    if (!given.is_array() || given.empty() || given.size() > kMostWords) throw std::runtime_error(say("命令应为参数的数组"));
    std::size_t length = 0;
    for (const Json& w : given) {
        if (!w.is_string()) throw std::runtime_error(say("命令的参数应为文字"));
        const auto& word = w.get_ref<const std::string&>();
        length += word.size();
        // 各种 shell 对引号里的单引号处理不同
        if (std::ranges::any_of(word, [](unsigned char c) { return c < 0x20 || c == 0x7f || c == '\''; }))
            throw std::runtime_error(say("命令中不能有控制字符和单引号"));
    }
    if (length > kLongest) throw std::runtime_error(say("命令过长"));
    // 只是程序的名称，由用户的 shell 查找
    const auto& program = given[0].get_ref<const std::string&>();
    if (!only(program, "_-.") || program.starts_with('-')) throw std::runtime_error(say("命令应以程序的名称开头"));
    return given;
}

}  // namespace

Json resumeFrom(const Json& given) {
    if (!given.is_object() || !given.contains("argv")) throw std::runtime_error(say("缺少 argv"));
    const std::string file = text(given, "file");
    if (!file.empty() && !file.starts_with('/')) throw std::runtime_error(say("file 应为完整的路径"));
    Json r{{"argv", wordsFrom(given["argv"])}, {"file", file}, {"fresh", nullptr}};
    if (const auto it = given.find("fresh"); it != given.end() && !it->is_null()) r["fresh"] = wordsFrom(*it);
    return r;
}

std::string commandLine(const Json& argv) {
    std::string line;
    for (const Json& w : argv) {
        const auto& word = w.get_ref<const std::string&>();
        if (!line.empty()) line += ' ';
        line += only(word, "_-./:@%+=") ? word : "'" + word + "'";
    }
    return line;
}

}  // namespace cerdr
