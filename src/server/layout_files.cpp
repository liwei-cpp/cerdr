#include "server/layout_files.h"

#include <filesystem>
#include <regex>
#include <stdexcept>

#include "server/config_reader.h"
#include "server/text_file.h"

namespace fs = std::filesystem;

namespace cerdr {
namespace {

// 只改 layout 这一项，用户写的注释和格式保持不变
std::string withLayout(const std::string& text, const std::string& id) {
    Json wanted = Json::parse(text, nullptr, true, true);
    const bool empty = wanted.empty(), has = wanted.contains("layout");
    wanted["layout"] = id;
    const std::string entry = "\"layout\": " + Json(id).dump();
    std::string edited = text;
    if (std::smatch m; has && std::regex_search(text, m, std::regex("\"layout\"\\s*:\\s*\"[^\"\\\\]*\"")))
        edited.replace(static_cast<std::size_t>(m.position()), static_cast<std::size_t>(m.length()), entry);
    else if (const auto at = text.find('{'); !has && at != std::string::npos)
        edited.insert(at + 1, "\n  " + entry + (empty ? "\n" : ","));
    // 例如注释中也有同样的文字，改错了地方
    const bool right = Json::parse(edited, nullptr, false, true) == wanted;
    return right ? edited : wanted.dump(2) + "\n";
}

// settings.json 改用另一个 layout 以后的内容
std::string settingsWith(const fs::path& file, const std::string& id) {
    std::error_code ec;
    if (!fs::exists(file, ec)) return withLayout("{}\n", id);
    if (!readJson(file).is_object()) throw FormatError("settings.json 应为一个对象");
    return withLayout(readText(file.string()).value_or(""), id);
}

void write(const fs::path& file, const std::string& content) {
    if (const std::string error = writeText(file.string(), content); !error.empty()) throw FormatError(error);
}

}  // namespace

std::string chooseLayout(const CatalogDirs& dirs, const std::string& id) {
    const fs::path settings = fs::path(dirs.config) / "settings.json";
    try {
        write(settings, settingsWith(settings, id));
        return {};
    } catch (const std::exception& e) {
        return "没有写进 " + settings.string() + "：" + e.what();
    }
}

std::string writeLayout(const CatalogDirs& dirs, const std::string& id, const Json& layout) {
    const fs::path settings = fs::path(dirs.config) / "settings.json", added = fs::path(dirs.config) / "layouts" / (id + ".json");
    std::error_code ec;
    for (const fs::path& d : {fs::path(dirs.bundled), fs::path(dirs.config)})
        for (const fs::path& p : {d / "layouts" / (id + ".json"), d / "layouts" / id})
            if (fs::exists(p, ec)) return "已经有名为 " + id + " 的 layout";
    try {
        const std::string next = settingsWith(settings, id);  // 有错误时什么都不写
        write(added, layout.dump(2) + "\n");
        try {
            write(settings, next);
        } catch (const std::exception&) {
            fs::remove(added, ec);  // 不留下没有用上的
            throw;
        }
        return {};
    } catch (const std::exception& e) {
        return std::string("没有保存：") + e.what();
    }
}

}  // namespace cerdr
