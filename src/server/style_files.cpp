#include "server/style_files.h"

#include <algorithm>
#include <stdexcept>
#include <vector>

#include "common/paths.h"
#include "server/fields.h"

namespace fs = std::filesystem;

namespace cerdr {
namespace {

// 收起来的样式，见 styles.cpp。只有 cerdr 自己会改动它们，因此不监视
std::vector<ModStyle::Earlier> earlier(const fs::path& dir) {
    constexpr std::size_t kShown = 12;
    std::error_code ec;
    std::vector<fs::path> found;
    for (const auto& e : fs::directory_iterator(dir, ec)) found.push_back(e.path());
    std::ranges::sort(found, std::greater());
    if (found.size() > kShown) found.resize(kShown);
    std::vector<ModStyle::Earlier> all;
    for (const fs::path& p : found) {
        std::string icon;
        try {
            if (const std::string name = text(readJson(p / "style.json"), "icon"); !name.empty()) {
                const fs::path file = (p / expandHome(name)).lexically_normal();
                if (fs::is_regular_file(file, ec)) icon = file.string();
            }
        } catch (const std::exception&) {  // 换回来以后再说明哪里写错了
        }
        all.push_back({p.filename().string(), icon});
    }
    return all;
}

// file 中为名为 id 的 mod 写的样式，改变前面决定的。where 说明在文件的什么地方；kept 记下有效的部分
void apply(ConfigReader& read, const fs::path& file, const std::string& where, const std::string& id, const Json& given,
           const std::string& revision, bool byUser, Json* kept) {
    CatalogData& out = read.out();
    const auto place = [&](const Json& path) {
        const fs::path p = (file.parent_path() / expandHome(path.get<std::string>())).lexically_normal();
        std::error_code ec;
        if (!fs::is_regular_file(p, ec)) throw FormatError("找不到文件 " + path.get<std::string>());
        return p.string();
    };
    const Mod* m = out.mod(id);
    if (!m) {  // 先留着，装上以后生效
        std::vector<std::string> ids;
        for (const Mod& one : out.mods) ids.push_back(one.id);
        if (const std::string near = nearName(id, ids); !near.empty() && !std::ranges::count(out.installed, id))
            read.problem(file, "styles：没有安装 " + id + "，是不是 " + near);
        if (kept) (*kept)[id].update(given);
        return;
    }
    ModStyle& s = out.styles[id];
    if (!given.empty()) s.from = !byUser ? "layout" : kept ? "user" : "settings";
    const auto attempt = [&](const std::string& name, const auto& change) {
        try {
            change();
        } catch (const std::exception& e) {
            read.problem(file, where + name + e.what());
        }
    };
    if (given.contains("icon"))
        attempt("icon：", [&] {
            s.icon = place(given["icon"]);
            s.iconRevision = revision;
            s.ownIcon = byUser;
            if (kept) (*kept)[id]["icon"] = s.icon;
        });
    for (const auto& [name, v] : given.value("options", Json::object()).items())
        attempt("options：", [&, &name = name, &v = v] {
            if (m->options.empty()) throw FormatError("“" + m->title + "”没有可以调整的选项");
            const bool isFile = m->options.contains(name) && text(m->options[name], "type") == "path" && v.is_string();
            const Json value = checkedFields(m->options, {{name, isFile ? Json(place(v)) : v}}).at(name);
            s.options[name]["value"] = value;
            if (isFile) s.options[name]["revision"] = revision;
            if (kept) (*kept)[id]["options"][name] = value;
        });
}

}  // namespace

std::string optionsProblem(const Json& options) {
    if (const std::string wrong = fieldsProblem(options); !wrong.empty()) return wrong;
    for (const auto& [name, option] : options.items()) {
        if (!option.contains("default")) return name + " 缺少 default";
        const std::string type = text(option, "type");
        if (type == "path" && option["default"] == "") continue;  // 默认没有
        try {
            checkedFields(options, {{name, option["default"]}});
        } catch (const std::invalid_argument& e) {
            return std::string("default：") + e.what();
        }
    }
    return {};
}

void readStyles(ConfigReader& read, const fs::path& own, const fs::path& settings) {
    CatalogData& out = read.out();
    for (const Mod& m : out.mods) {
        ModStyle& s = out.styles[m.id];
        if (!m.icon.empty()) s.icon = (fs::path(m.dir) / m.icon).string();
        s.iconRevision = m.revision;
        s.options = m.options;
        for (Json& option : s.options) option["value"] = option["default"];
    }
    const auto each = [&](const fs::path& file, const Json& from, const std::string& revision, bool byUser, Json* kept) {
        for (const auto& [id, style] : from.items()) apply(read, file, "styles：" + id + "：", id, style, revision, byUser, kept);
    };
    each(out.layoutFile, out.layout.value("styles", Json::object()), out.layoutRevision, false, &out.layoutStyles);
    if (own.empty()) return;
    read.watch(own);
    for (auto& [id, s] : out.styles) s.earlier = earlier(own / ".old" / out.layoutId / id);
    for (const fs::path& p : read.list(own / out.layoutId)) {
        std::error_code ec;
        const fs::path file = p / "style.json";
        if (!fs::is_directory(p, ec)) continue;
        const std::string revision = read.watchTree(p);
        if (!fs::exists(file, ec)) continue;
        Json& style = out.styleFiles[file.string()];
        try {
            style = read.known(ConfigFile::Style, file, readJson(file));
        } catch (const std::exception& e) {
            read.problem(file, e.what());
            const auto before = read.old().styleFiles.find(file.string());
            style = before != read.old().styleFiles.end() ? before->second : Json::object();
        }
        apply(read, file, "", p.filename().string(), style, revision, true, &out.layoutStyles);
    }
    each(settings, out.settings.value("styles", Json::object()), "", true, nullptr);
}

}  // namespace cerdr
