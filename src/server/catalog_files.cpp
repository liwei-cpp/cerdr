#include "server/catalog_files.h"

#include <sys/stat.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>

#include "server/fields.h"

namespace fs = std::filesystem;

namespace cerdr {
namespace {

constexpr std::size_t kMaxFiles = 2000;  // 一个目录中最多查看的文件数
constexpr std::size_t kRecent = 3;       // 工具栏上最近使用的 mod 的个数
constexpr const char* kToolbar = "mod.bar";

const std::set<std::string> kAreas = {"left", "main", "right", "top", "bottom", "tab", "float"};

struct FormatError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

Json readJson(const fs::path& file) {
    std::ifstream in(file);
    if (!in) throw FormatError("无法读取");
    std::stringstream s;
    s << in.rdbuf();
    try {
        // 允许注释，方便用户在设置中做说明
        return Json::parse(s.str(), nullptr, true, true);
    } catch (const Json::parse_error& e) {
        const std::string before = s.str().substr(0, e.byte);
        throw FormatError("第 " + std::to_string(1 + std::ranges::count(before, '\n')) + " 行附近有语法错误");
    }
}

std::string required(const Json& j, const char* key) {
    const std::string v = text(j, key);
    if (v.empty()) throw FormatError(std::string("缺少 ") + key);
    return v;
}

void check(const std::string& value, const std::set<std::string>& allowed, const char* key) {
    if (!allowed.contains(value)) throw FormatError(std::string(key) + " 不能是 " + value);
}

// 快捷键写成统一的形式：小写，修饰键按固定的顺序
std::string keyName(const std::string& written) {
    static const std::vector<std::string> kMods = {"ctrl", "alt", "shift", "meta"};
    static const std::set<std::string> kNames = {
        "up", "down", "left", "right", "home", "end", "pageup", "pagedown", "insert", "delete",
        "return", "tab", "space", "escape", "backspace", "plus", "minus"};
    std::string lower;
    for (const char c : written) lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    std::set<std::string> held;
    std::string key;
    std::stringstream parts(lower);
    for (std::string part; std::getline(parts, part, '+');) {
        if (std::ranges::find(kMods, part) != kMods.end())
            held.insert(part);
        else if (key.empty())
            key = part;
        else
            throw FormatError("快捷键 " + written + " 中有多个按键");
    }
    const bool function = key.size() > 1 && key[0] == 'f' && key.find_first_not_of("0123456789", 1) == key.npos;
    if (key.size() != 1 && !function && !kNames.contains(key)) throw FormatError("不认识快捷键 " + written);
    // 否则会妨碍输入文字
    if (!function && !held.contains("ctrl") && !held.contains("alt") && !held.contains("meta"))
        throw FormatError("快捷键 " + written + " 需要 Ctrl、Alt 或 Meta");
    std::string name;
    for (const auto& m : kMods)
        if (held.contains(m)) name += m + '+';
    return name + key;
}

class Reader {
public:
    Reader(const CatalogData& previous, CatalogData& out) : old_(previous), out_(out) {}

    // 目录按名称排列，结果与文件系统的顺序无关
    std::vector<fs::path> list(const fs::path& dir) {
        std::error_code ec;
        std::vector<fs::path> found;
        for (const auto& e : fs::directory_iterator(dir, ec))
            if (!e.path().filename().string().starts_with('.')) found.push_back(e.path());
        watch(dir);
        std::ranges::sort(found);
        return found;
    }

    void functions(const fs::path& root, const fs::path& dir) {
        for (const fs::path& p : list(dir)) {
            std::error_code ec;
            if (fs::is_directory(p, ec)) {
                functions(root, p);
                continue;
            }
            if (p.extension() != ".json") continue;
            const std::string id = p.lexically_relative(root).replace_extension().string();
            Json f;
            try {
                f = readJson(p);
                if (required(f, "id") != id) throw FormatError("id 应与文件名相同，写作 " + id);
                if (num(f, "version", 0) < 1) throw FormatError("缺少 version");
                required(f, "title");
                required(f, "description");
                if (!f.contains("input")) throw FormatError("缺少 input");
                for (const char* part : {"input", "output"})
                    if (f.contains(part))
                        if (const std::string wrong = fieldsProblem(f[part]); !wrong.empty())
                            throw FormatError(std::string(part) + " 中的 " + wrong);
            } catch (const std::exception& e) {
                problem(p, e.what());
                const auto it = old_.functions.find(id);
                if (it == old_.functions.end()) continue;
                f = it->second;
            }
            const auto [it, isNew] = out_.functions.try_emplace(id, f);
            if (!isNew && it->second != f) problem(p, "功能 " + id + " 已有不同的定义，忽略这一份");
        }
    }

    void mod(const fs::path& dir, bool bundled) {
        Mod m;
        const std::string id = dir.filename().string();
        try {
            const Json j = readJson(dir / "mod.json");
            m.id = required(j, "id");
            if (m.id != id) throw FormatError("id 应与目录名相同，写作 " + id);
            m.title = required(j, "title");
            m.main = required(j, "main");
            m.icon = text(j, "icon");
            m.placement = text(j, "placement", "right");
            m.scope = text(j, "scope", "workspace");
            check(m.placement, kAreas, "placement");
            check(m.scope, {"workspace", "window"}, "scope");
            if (const auto it = j.find("provides"); it != j.end()) {
                if (!it->is_array()) throw FormatError("provides 应为数组");
                for (const Json& f : *it)
                    if (f.is_string()) m.provides.push_back(f.get<std::string>());
            }
            m.multiple = flag(j, "multiple");
            m.background = flag(j, "background");
            m.bundled = bundled;
            m.dir = dir.string();
            if (!fs::exists(dir / m.main)) throw FormatError("找不到 " + m.main);
        } catch (const std::exception& e) {
            problem(dir / "mod.json", e.what());
            const Mod* before = old_.mod(id);
            if (!before || before->dir != dir.string()) {
                watchTree(dir);
                return;
            }
            m = *before;
        }
        m.revision = watchTree(dir);
        if (out_.mod(id)) return problem(dir / "mod.json", "已有名为 " + id + " 的 mod，忽略这一份");
        functions(dir / "functions", dir / "functions");
        triggers(dir / "triggers.json");
        out_.mods.push_back(std::move(m));
    }

    Json layout(const std::vector<fs::path>& dirs, const std::string& id) {
        for (const fs::path& dir : dirs) {
            const fs::path p = dir / (id + ".json");
            std::error_code ec;
            if (!fs::exists(p, ec)) continue;
            try {
                const Json j = readJson(p);
                if (!j.is_object()) throw FormatError("应为一个对象");
                for (const char* part : {"window", "workspace", "toolbar", "placements"}) {
                    if (!j.contains(part)) continue;
                    if (!j[part].is_array()) throw FormatError(std::string(part) + " 应为数组");
                    for (const Json& e : j[part]) {
                        if (!e.is_object() || (text(e, "function").empty() && text(e, "mod").empty()))
                            throw FormatError(std::string(part) + " 中的每一项都要写明 function 或 mod");
                        check(text(e, "area", "right"), kAreas, "area");
                    }
                }
                out_.layoutDir = dir.string();
                return j;
            } catch (const std::exception& e) {
                problem(p, e.what());
                out_.layoutDir = old_.layoutDir;
                return old_.layout;
            }
        }
        return nullptr;
    }

    // 逐条检查，有错误的一条不影响其余的
    void triggers(const fs::path& file) {
        std::error_code ec;
        if (!fs::exists(file, ec)) return;
        Json& rules = out_.triggerFiles[file.string()] = Json::array();
        Json all;
        try {
            all = readJson(file);
            if (!all.is_array()) throw FormatError("应为一个数组");
        } catch (const std::exception& e) {
            problem(file, e.what());
            if (const auto it = old_.triggerFiles.find(file.string()); it != old_.triggerFiles.end()) rules = it->second;
            return;
        }
        for (std::size_t i = 0; i < all.size(); ++i) {
            try {
                const Json& t = all[i];
                if (!t.is_object()) throw FormatError("应为一个对象");
                std::string on = required(t, "on");
                if (on.starts_with("key:"))
                    on = "key:" + keyName(on.substr(4));
                else
                    check(on, {"button", "click.path", "click.url"}, "on");
                // call 为 null 表示不使用这个快捷键，交给面板处理
                if (!t.contains("call") || (!t["call"].is_null() && text(t, "call").empty())) throw FormatError("缺少 call");
                if (t.contains("input") && !t["input"].is_object()) throw FormatError("input 应为一个对象");
                rules.push_back({{"on", on}, {"call", t["call"]}, {"input", t.value("input", Json::object())},
                                 {"match", text(t, "match")}});
            } catch (const std::exception& e) {
                problem(file, "第 " + std::to_string(i + 1) + " 条：" + e.what());
            }
        }
    }

    // 合并各处的规则，优先的在前：用户的、mod 的、自带的。
    // 快捷键例外：mod 不能占用已有的，因此自带的先于 mod
    void mergeTriggers(const fs::path& user, const fs::path& bundled) {
        std::map<std::string, bool> used;  // 已有的快捷键 → 是否由用户指定
        const auto rules = [&](const fs::path& file) {
            const auto it = out_.triggerFiles.find(file.string());
            return it != out_.triggerFiles.end() ? it->second : Json::array();
        };
        const auto keys = [&](const fs::path& file, bool byMod) {
            for (const Json& t : rules(file)) {
                const std::string on = text(t, "on");
                if (!on.starts_with("key:")) continue;
                const auto [it, isNew] = used.try_emplace(on, file == user);
                if (isNew && !t["call"].is_null()) out_.triggers.push_back(t);
                if (!isNew && byMod && !it->second)
                    problem(file, "快捷键 " + on.substr(4) + " 已经用于其它功能，这一条不生效");
            }
        };
        const auto others = [&](const fs::path& file) {
            for (const Json& t : rules(file))
                if (!text(t, "on").starts_with("key:")) out_.triggers.push_back(t);
        };
        std::vector<fs::path> mods;
        for (const Mod& m : out_.mods) mods.push_back(fs::path(m.dir) / "triggers.json");
        keys(user, false);
        keys(bundled, false);
        for (const auto& f : mods) keys(f, true);
        others(user);
        for (const auto& f : mods) others(f);
        others(bundled);
    }

    // 新建菜单的内容，去掉不能使用的项。没有设置时只有终端：agent 是在终端里运行的程序，不预先指定某一个
    void newMenu(const fs::path& file, bool safe) {
        const Json normal = Json::array({{{"title", "终端"}}});
        Json menu = Json::array();
        const auto it = out_.settings.find("newMenu");
        if (it != out_.settings.end() && !it->is_array()) problem(file, "newMenu 应为数组");
        if (it != out_.settings.end() && it->is_array())
            for (const Json& e : *it) {
                const std::string title = e.is_object() ? text(e, "title") : "", id = e.is_object() ? text(e, "mod") : "";
                const Mod* m = out_.mod(id);
                if (title.empty())
                    problem(file, "newMenu 中的每一项都要有 title");
                else if (!id.empty() && !m && !safe)
                    problem(file, "newMenu 中的“" + title + "”：没有安装名为 " + id + " 的 mod");
                else if (m && m->perWindow())
                    problem(file, "newMenu 中的“" + title + "”：" + id + " 由整个窗口共用，不能作为工作区的主体");
                else if (id.empty() || m)
                    menu.push_back(e);
            }
        out_.settings["newMenu"] = menu.empty() ? normal : menu;
    }

    void problem(const fs::path& file, const std::string& what) {
        out_.problems.push_back(file.string() + "：" + what);
    }

    void watch(const fs::path& dir) {
        struct stat st{};
        if (::stat(dir.c_str(), &st) == 0) out_.folders.push_back({dir.string(), st.st_ino});
    }

private:
    // 记下目录中的所有文件夹，返回由文件的时间和大小算出的版本
    std::string watchTree(const fs::path& dir) {
        std::error_code ec;
        const fs::path real = fs::canonical(dir, ec);  // 安装的 mod 可以是链接
        watch(real);
        std::vector<std::string> files;
        auto it = fs::recursive_directory_iterator(real, ec);
        for (; !ec && it != fs::recursive_directory_iterator() && files.size() < kMaxFiles; it.increment(ec)) {
            if (it->path().filename().string().starts_with('.')) {
                it.disable_recursion_pending();
                continue;
            }
            struct stat st{};
            if (::stat(it->path().c_str(), &st) != 0) continue;
            if (S_ISDIR(st.st_mode))
                watch(it->path());
            else
                files.push_back(it->path().string() + '|' + std::to_string(st.st_size) + '|' +
                                std::to_string(st.st_mtim.tv_sec) + '.' + std::to_string(st.st_mtim.tv_nsec));
        }
        std::ranges::sort(files);
        std::string all;
        for (const auto& f : files) all += f + '\n';
        return std::to_string(std::hash<std::string>{}(all));
    }

    const CatalogData& old_;
    CatalogData& out_;
};

}  // namespace

bool Mod::canProvide(const std::string& function) const {
    return std::ranges::find(provides, function) != provides.end();
}

const Mod* CatalogData::mod(const std::string& id) const {
    const auto it = std::ranges::find(mods, id, &Mod::id);
    return it != mods.end() ? &*it : nullptr;
}

std::vector<const Mod*> CatalogData::providers(const std::string& function) const {
    std::vector<const Mod*> found;
    for (const Mod& m : mods)
        if (m.canProvide(function)) found.push_back(&m);
    return found;
}

Placement CatalogData::place(const std::string& function, const Mod& mod) const {
    const Json* byFunction = nullptr;
    if (const auto it = layout.find("placements"); it != layout.end())
        for (const Json& e : *it) {
            if (text(e, "mod") == mod.id) return {text(e, "area", mod.placement), num(e, "size", 0)};
            if (!byFunction && !function.empty() && text(e, "function") == function) byFunction = &e;
        }
    if (byFunction) return {text(*byFunction, "area", mod.placement), num(*byFunction, "size", 0)};
    return {mod.placement, 0};
}

bool CatalogData::openable(const Mod& mod) const {
    if (mod.background) return false;
    return std::ranges::none_of(mods, [&](const Mod& frame) {
        return frame.bundled && frame.perWindow() &&
               std::ranges::any_of(frame.provides, [&](const auto& f) { return mod.canProvide(f); });
    });
}

const Mod* CatalogData::chosen(const Json& entry) const {
    if (const std::string id = text(entry, "mod"); !id.empty()) return mod(id);
    const auto candidates = providers(text(entry, "function"));
    return candidates.empty() ? nullptr : candidates.front();
}

// 先是 layout 指定的，然后是最近使用的
Json CatalogData::toolbar(const std::vector<Recent>& recent) const {
    Json buttons = Json::array();
    std::set<std::string> shown;
    if (const auto it = layout.find("toolbar"); it != layout.end())
        for (const Json& e : *it) {
            const Mod* m = chosen(e);
            if (!m || !shown.insert(m->id).second) continue;
            const std::string icon = text(e, "icon");
            buttons.push_back({{"mod", m->id}, {"function", text(e, "function")},
                               {"icon", icon.empty() ? "" : (fs::path(layoutDir) / icon).string()}});
        }
    for (const Recent& r : recent)
        if (const Mod* m = mod(r.mod); m && openable(*m) && shown.insert(m->id).second)
            buttons.push_back({{"mod", m->id}, {"function", ""}, {"icon", ""}});
    return buttons;
}

void CatalogData::markUsed(std::vector<Recent>& recent, const std::string& id) const {
    const Mod* m = mod(id);
    if (!m || !openable(*m)) return;
    if (const auto it = layout.find("toolbar"); it != layout.end())
        for (const Json& e : *it)
            if (chosen(e) == m) return;  // 已经有固定的按钮
    int last = 0;
    for (const Recent& r : recent) last = std::max(last, r.used);
    auto place = std::ranges::find(recent, id, &Recent::mod);
    if (place == recent.end() && recent.size() < kRecent) place = recent.insert(recent.end(), Recent{});
    // 已经卸载的最先让出位置
    if (place == recent.end())
        place = std::ranges::min_element(recent, {}, [&](const Recent& r) { return mod(r.mod) ? r.used : -1; });
    *place = {id, last + 1};
}

Json CatalogData::describe(const std::vector<Recent>& recent) const {
    Json m = Json::array(), f = Json::array();
    for (const Mod& x : mods)
        m.push_back({{"id", x.id}, {"title", x.title}, {"icon", x.icon}, {"main", x.main}, {"dir", x.dir},
                     {"revision", x.revision}, {"scope", x.scope}, {"provides", x.provides},
                     {"multiple", x.multiple}, {"background", x.background}, {"bundled", x.bundled},
                     {"openable", openable(x)}});
    for (const auto& [id, definition] : functions) {
        Json x = definition;
        x["providers"] = Json::array();
        for (const Mod* p : providers(id)) x["providers"].push_back(p->id);
        f.push_back(std::move(x));
    }
    // 窗口不重复选择位置的规则，由这里补全
    Json shown = layout;
    if (shown.contains("window"))
        for (Json& e : shown["window"])
            if (const Mod* x = chosen(e); x && !e.contains("area")) e["area"] = place(text(e, "function"), *x).area;
    return {{"mods", m},           {"functions", f}, {"layout", std::move(shown)}, {"toolbar", toolbar(recent)},
            {"triggers", triggers}, {"settings", settings}, {"problems", problems}};
}

CatalogData readCatalog(const CatalogDirs& dirs, const CatalogData& previous, bool safe) {
    CatalogData out;
    Reader read(previous, out);
    const fs::path bundled = dirs.bundled, config = dirs.config;

    std::error_code ec;
    if (fs::exists(config / "settings.json", ec)) {
        try {
            out.settings = readJson(config / "settings.json");
            if (!out.settings.is_object()) throw FormatError("应为一个对象");
        } catch (const std::exception& e) {
            read.problem(config / "settings.json", e.what());
            out.settings = previous.settings;
        }
    }
    read.watch(config);
    read.triggers(bundled / "triggers.json");
    if (!safe) read.triggers(config / "triggers.json");
    read.functions(bundled / "functions", bundled / "functions");

    // 自带的 mod 占用自己的名称，因此先读取；选择时排在最后
    for (const fs::path& p : read.list(bundled / "mods")) read.mod(p, true);
    out.installed = previous.installed;
    if (!safe) {
        const std::size_t count = out.mods.size();
        std::vector<std::string> present;
        for (const fs::path& p : read.list(config / "mods"))
            if (fs::is_directory(p, ec)) present.push_back(p.filename().string());
        std::erase_if(out.installed, [&](const auto& id) { return std::ranges::find(present, id) == present.end(); });
        for (const auto& id : present)
            if (std::ranges::find(out.installed, id) == out.installed.end()) out.installed.push_back(id);
        for (const auto& id : out.installed) read.mod(config / "mods" / id, false);
        std::ranges::rotate(out.mods, out.mods.begin() + static_cast<std::ptrdiff_t>(count));
        read.functions(config / "functions", config / "functions");
        read.watch(config / "layouts");
    }

    const std::string wanted = safe ? "main" : text(out.settings, "layout", "main");
    std::vector<fs::path> layouts{bundled / "layouts"};
    if (!safe) layouts.push_back(config / "layouts");
    out.layout = read.layout(layouts, wanted);
    if (out.layout.is_null()) {
        read.problem(config / "settings.json", "找不到名为 " + wanted + " 的 layout");
        out.layout = read.layout({bundled / "layouts"}, "main");
    }
    if (!out.layout.is_object()) out.layout = Json::object();
    // 没有工具栏的 layout 自动补上，保证总能打开任何 mod
    Json& window = out.layout["window"];
    if (!window.is_array()) window = Json::array();
    if (std::ranges::none_of(window, [&](const Json& e) {
            const Mod* m = out.mod(text(e, "mod"));
            return text(e, "function") == kToolbar || (m && m->canProvide(kToolbar));
        }))
        window.push_back({{"function", kToolbar}, {"area", "top"}});

    read.mergeTriggers(safe ? fs::path() : config / "triggers.json", bundled / "triggers.json");
    read.newMenu(config / "settings.json", safe);

    std::ranges::sort(out.folders);
    const auto rest = std::ranges::unique(out.folders);
    out.folders.erase(rest.begin(), rest.end());
    return out;
}

}  // namespace cerdr
