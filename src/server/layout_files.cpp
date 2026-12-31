#include "server/layout_files.h"

#include <filesystem>
#include <regex>
#include <stdexcept>
#include <vector>

#include "common/say.h"
#include "server/config_reader.h"
#include "server/text_file.h"

namespace fs = std::filesystem;

namespace cerdr {
namespace {

// 只改一项，用户写的注释和格式保持不变。原来的值是对象或数组时做不到，这时整个重写
std::string withSetting(const std::string& text, const std::string& name, const Json& value) {
    Json wanted = Json::parse(text, nullptr, true, true);
    const bool empty = wanted.empty(), has = wanted.contains(name), remove = value.is_null();
    if (remove && !has) return text;
    if (remove) wanted.erase(name);
    else wanted[name] = value;
    const std::string entry = Json(name).dump() + ": " + value.dump();
    const auto right = [&](const std::string& edited) { return Json::parse(edited, nullptr, false, true) == wanted; };
    if (has) {
        const std::string old = Json(name).dump() + R"(\s*:\s*(?:"[^"\\]*"|true|false|-?[0-9.]+))";
        // 去掉时连同它后面的逗号和换行；是最后一项时连同它前面的逗号，留下逗号和它之间的注释
        const std::vector<std::string> ways = remove ? std::vector<std::string>{old + R"(\s*,[ \t]*(?:\n[ \t]*)?)", R"(,((?:\s|//[^\n]*)*))" + old, old} : std::vector<std::string>{old};
        for (const std::string& way : ways) {
            const std::regex pattern(way);
            // 注释里和别的对象里也可能有同样的文字，因此逐个试
            for (std::sregex_iterator m(text.begin(), text.end(), pattern), end; m != end; ++m) {
                const auto at = static_cast<std::size_t>(m->position()), size = static_cast<std::size_t>(m->length());
                std::string put = remove ? m->str(1) : entry, edited = text;  // 没有这一组时为空
                // 后面还有注释时留下换行，否则它会接到上一项的后面
                const std::size_t next = text.find_first_not_of(" \t", at + size);
                if (remove && (next == std::string::npos || text[next] != '/')) put.erase(put.find_last_not_of(" \t\n") + 1);
                edited.replace(at, size, put);
                if (right(edited)) return edited;
            }
        }
    } else if (const auto at = text.find('{'); at != std::string::npos) {
        std::string edited = text;
        edited.insert(at + 1, "\n  " + entry + (empty ? "\n" : ","));
        if (right(edited)) return edited;
    }
    return wanted.dump(2) + "\n";
}

// settings.json 修改一项以后的内容
std::string settingsWith(const fs::path& file, const std::string& name, const Json& value) {
    std::error_code ec;
    if (!fs::exists(file, ec)) return withSetting("{}\n", name, value);
    if (!readJson(file).is_object()) throw FormatError(say("settings.json 应为一个对象"));
    return withSetting(readText(file.string()).value_or(""), name, value);
}

void write(const fs::path& file, const std::string& content) {
    if (const std::string error = writeText(file.string(), content); !error.empty()) throw FormatError(error);
}

}  // namespace

std::string changeSetting(const CatalogDirs& dirs, const std::string& name, const Json& value) {
    const fs::path settings = fs::path(dirs.config) / "settings.json";
    try {
        write(settings, settingsWith(settings, name, value));
        return {};
    } catch (const std::exception& e) {
        return say("没有写进 {}：{}", settings.string(), e.what());
    }
}

std::string writeLayout(const CatalogDirs& dirs, const std::string& id, const Json& layout) {
    const fs::path settings = fs::path(dirs.config) / "settings.json", added = fs::path(dirs.config) / "layouts" / (id + ".json");
    std::error_code ec;
    for (const fs::path& d : {fs::path(dirs.bundled), fs::path(dirs.config)})
        for (const fs::path& p : {d / "layouts" / (id + ".json"), d / "layouts" / id})
            if (fs::exists(p, ec)) return say("已经有名为 {} 的 layout", id);
    try {
        const std::string next = settingsWith(settings, "layout", id);  // 有错误时什么都不写
        write(added, layout.dump(2) + "\n");
        try {
            write(settings, next);
        } catch (const std::exception&) {
            fs::remove(added, ec);  // 不留下没有用上的
            throw;
        }
        return {};
    } catch (const std::exception& e) {
        return say("没有保存：{}", e.what());
    }
}

}  // namespace cerdr
