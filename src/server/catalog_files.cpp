#include "server/catalog_files.h"

#include <sys/stat.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>

#include "common/paths.h"
#include "server/arrangement.h"
#include "server/config_fields.h"
#include "server/themes.h"
#include "server/fields.h"
#include "server/text_file.h"

namespace fs = std::filesystem;

namespace cerdr {
namespace {

constexpr std::size_t kMaxFiles = 2000;  // 一个目录中最多查看的文件数
constexpr const char* kToolbar = "mod.bar";

const std::set<std::string> kAreas = {"left", "main", "right", "top", "bottom"};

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
                f = known(ConfigFile::Function, p, readJson(p));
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
            const Json j = known(ConfigFile::Mod, dir / "mod.json", readJson(dir / "mod.json"));
            m.id = required(j, "id");
            if (m.id != id) throw FormatError("id 应与目录名相同，写作 " + id);
            m.title = required(j, "title");
            m.main = required(j, "main");
            m.icon = text(j, "icon");
            m.plugin = text(j, "plugin");
            // 也是 QML 模块的名称。不能遮住 Qt 和 cerdr 自己的模块
            if (!m.plugin.empty() && (!std::regex_match(m.plugin, std::regex("[A-Z][A-Za-z0-9_]*")) ||
                                      m.plugin.starts_with("Qt") || m.plugin.starts_with("Cerdr")))
                throw FormatError("plugin 应为大写字母开头的模块名，不能以 Qt 或 Cerdr 开头");
            for (const Mod& other : out_.mods)
                if (!m.plugin.empty() && other.plugin == m.plugin) throw FormatError("plugin 与 " + other.id + " 的重名");
            m.area = text(j, "area");
            m.scope = text(j, "scope");
            check(m.area, kAreas, "area");
            check(m.scope, {"workspace", "window", "panel"}, "scope");
            m.provides = j.value("provides", std::vector<std::string>{});
            m.multiple = flag(j, "multiple");
            const Json& least = j["minimum"];
            m.minWidth = real(least, "width", 0);
            m.minHeight = real(least, "height", 0);
            m.minColumns = num(least, "columns", 0);
            m.minRows = num(least, "rows", 0);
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
        if (!m.plugin.empty()) m.pluginRevision = watchTree(dir / m.plugin);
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
                const Json j = known(ConfigFile::Layout, p, readJson(p));
                for (const char* part : {"window", "workspace"})
                    if (j.contains(part)) tree(j[part], part);
                for (const std::string part : {"panel", "toolbar"})
                    for (const Json& e : j.value(part, Json::array()))
                        if (text(e, "function").empty() && text(e, "mod").empty())
                            throw FormatError(part + " 中的每一项都要写明 function 或 mod");
                out_.layoutDir = dir.string();
                out_.layoutId = id;
                return j;
            } catch (const std::exception& e) {
                problem(p, e.what());
                out_.layoutDir = old_.layoutDir;
                out_.layoutId = old_.layoutId;
                return old_.layout;
            }
        }
        return nullptr;
    }

    // 用切分树表示的摆放方式
    static void tree(const Json& j, const std::string& part) {
        try {
            Arrangement a = Arrangement::read(j);
            const auto contents = std::ranges::count_if(a.slots(), [](const auto* s) { return s->content; });
            if (part == "window" && contents != 1) throw FormatError("应当有一处 content，用来显示工作区");
            if (part != "window" && contents != 0) throw FormatError("不能有 content");
        } catch (const std::exception& e) {
            throw FormatError(part + "：" + e.what());
        }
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
                const Json t = known(ConfigFile::Trigger, file, all[i], "第 " + std::to_string(i + 1) + " 条：");
                std::string on = required(t, "on");
                if (on.starts_with("key:"))
                    on = "key:" + keyName(on.substr(4));
                else
                    check(on, {"button", "click.path", "click.folder", "click.url"}, "on");
                // call 为 null 表示不使用这个快捷键，交给面板处理
                if (!t.contains("call") || (!t["call"].is_null() && text(t, "call").empty())) throw FormatError("缺少 call");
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
        for (const Json& e : out_.settings.value("newMenu", Json::array())) {
            const std::string title = text(e, "title"), id = text(e, "mod");
            const Mod* m = out_.mod(id);
            if (title.empty())
                problem(file, "newMenu 中的每一项都要有 title");
            else if (!id.empty() && !m && !safe)
                problem(file, "newMenu 中的“" + title + "”：没有安装名为 " + id + " 的 mod");
            else if (m && !m->inWorkspace())
                problem(file, "newMenu 中的“" + title + "”：" + id + " 是窗口框架的一部分，不能作为工作区的主体");
            else if (id.empty() || m)
                menu.push_back(e);
        }
        out_.settings["newMenu"] = menu.empty() ? normal : menu;
    }

    // file 中写的 theme 改变前面决定的。可以是主题的名称，或者一个对象，其中的 base 是主题的名称
    void theme(const std::vector<fs::path>& dirs, const fs::path& file, const Json& from) {
        const std::string base = from.is_string() ? from.get<std::string>() : text(from, "base");
        if (!base.empty()) {
            const Json found = themeFile(dirs, base);
            if (found.is_object()) out_.theme = found;
            else problem(file, "找不到名为 " + base + " 的主题");
        }
        if (from.is_object()) out_.theme = changedTheme(std::move(out_.theme), rightTheme(file, from));
    }

    // 自带的声音。普通的通知默认不响：终端里按 Tab 补全也会响铃
    void standardSounds(const fs::path& dir) {
        sounds_ = dir;
        for (const char* state : {"done", "blocked", "error"}) out_.sounds[state] = standardSound(state);
    }

    // file 中的 sounds 改变前面决定的。false 不播放，true 用自带的，文字是声音文件，可以相对于 file 所在的目录
    void sounds(const fs::path& file, const Json& from) {
        if (from.is_boolean()) {
            out_.sounds.clear();
            if (from.get<bool>()) standardSounds(sounds_);
        }
        if (!from.is_object()) return;
        for (const auto& [state, v] : from.items()) {
            if (v.is_boolean()) {
                out_.sounds.erase(state);
                if (v.get<bool>()) out_.sounds[state] = standardSound(state);
                continue;
            }
            const fs::path sound = file.parent_path() / expandHome(v.get<std::string>());
            std::error_code ec;
            if (fs::is_regular_file(sound, ec)) out_.sounds[state] = sound.string();
            else problem(file, "sounds 中的 " + state + "：没有文件 " + sound.string());
        }
    }

    void worktreeFolder(const fs::path& file) {
        const auto it = out_.settings.find("worktreeFolder");
        if (it == out_.settings.end() || expandHome(it->get<std::string>()).starts_with('/')) return;
        problem(file, "worktreeFolder 应为绝对路径，或者以 ~/ 开头");
        out_.settings.erase(it);
    }

    // 只留下认识的字段，其余的告诉用户。where 说明在文件的什么地方
    Json known(ConfigFile kind, const fs::path& file, const Json& given, const std::string& where = {}) {
        if (!given.is_object()) throw FormatError("应为一个对象");
        std::vector<std::string> problems;
        Json j = knownFields(kind, given, problems);
        for (const std::string& p : problems) problem(file, where + p);
        return j;
    }

    void problem(const fs::path& file, const std::string& what) {
        out_.problems.push_back(file.string() + "：" + what);
    }

    void watch(const fs::path& dir) {
        struct stat st{};
        if (::stat(dir.c_str(), &st) == 0) out_.folders.push_back({dir.string(), st.st_ino});
    }

private:
    Json rightTheme(const fs::path& file, Json theme) {
        const auto it = theme.find("terminalColors");
        if (it == theme.end() || it->size() == 16) return theme;
        problem(file, "terminalColors 应有 16 种颜色，现在有 " + std::to_string(it->size()) + " 种");
        theme.erase(it);
        return theme;
    }

    // 没有这个主题时为空
    Json themeFile(const std::vector<fs::path>& dirs, const std::string& id) {
        if (const auto it = out_.themeFiles.find(id); it != out_.themeFiles.end()) return it->second;
        std::error_code ec;
        const auto dir = std::ranges::find_if(dirs, [&](const fs::path& d) { return fs::exists(d / (id + ".json"), ec); });
        if (dir == dirs.end() || id.find('/') != id.npos) return nullptr;
        const fs::path p = *dir / (id + ".json");
        Json theme;
        try {
            theme = rightTheme(p, known(ConfigFile::Theme, p, readJson(p)));
            if (theme.erase("base")) problem(p, "主题文件中不能写 base，它只用在 layout 和设置中");
        } catch (const std::exception& e) {
            problem(p, e.what());
            const auto before = old_.themeFiles.find(id);
            theme = before != old_.themeFiles.end() ? before->second : Json::object();
        }
        return out_.themeFiles[id] = std::move(theme);
    }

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

    std::string standardSound(const std::string& state) const {
        return (sounds_ / (state == "done" || state == "notice" ? "done.wav" : "blocked.wav")).string();
    }

    const CatalogData& old_;
    CatalogData& out_;
    fs::path sounds_;  // 自带的声音所在的目录
};

}  // namespace

bool Mod::canProvide(const std::string& function) const {
    return std::ranges::find(provides, function) != provides.end();
}

const Mod* CatalogData::mod(const std::string& id) const {
    const auto it = std::ranges::find(mods, id, &Mod::id);
    return it != mods.end() ? &*it : nullptr;
}

CatalogData readCatalog(const CatalogDirs& dirs, const CatalogData& previous, bool safe) {
    CatalogData out;
    Reader read(previous, out);
    const fs::path bundled = dirs.bundled, config = dirs.config;

    std::error_code ec;
    if (fs::exists(config / "settings.json", ec)) {
        try {
            out.settings = read.known(ConfigFile::Settings, config / "settings.json", readJson(config / "settings.json"));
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
    const Json own = read.layout(layouts, wanted);
    if (own.is_null()) read.problem(config / "settings.json", "找不到名为 " + wanted + " 的 layout");
    // 没有写的部分与自带的 main 相同，因此 layout 可以只改变其中一部分
    if (own.is_null() || out.layoutId != "main") {
        const std::string id = out.layoutId, dir = out.layoutDir;
        if (const Json main = read.layout({bundled / "layouts"}, "main"); main.is_object()) out.layout.update(main);
        if (!own.is_null()) out.layoutId = id, out.layoutDir = dir;
    }
    if (!own.is_null()) out.layout.update(own);
    if (safe) out.layoutId.clear();
    // 没有工具栏的 layout 自动补上，保证总能打开任何 mod
    Json& window = out.layout["window"];
    const auto isToolbar = [&](const std::string& function, const std::string& mod) {
        const Mod* m = out.mod(mod);
        return function == kToolbar || (m && m->canProvide(kToolbar));
    };
    Arrangement a = Arrangement::read(window);
    if (std::ranges::none_of(a.slots(), [&](const auto* s) { return isToolbar(s->function, s->mod); }))
        window = {{"column", Json::array({{{"function", kToolbar}, {"size", 34}}, Json(window)})}};

    read.mergeTriggers(safe ? fs::path() : config / "triggers.json", bundled / "triggers.json");
    read.newMenu(config / "settings.json", safe);
    read.worktreeFolder(config / "settings.json");
    // 后面的优先：自带的，layout，用户的设置
    std::vector<fs::path> themes{bundled / "themes"};
    if (!safe) themes.insert(themes.begin(), config / "themes");  // 可以复制自带的 dark 来修改
    read.theme(themes, bundled / "themes", "dark");
    if (!safe) {  // 主题写得看不清时，用安全模式恢复
        read.watch(config / "themes");
        read.theme(themes, fs::path(out.layoutDir) / (wanted + ".json"), out.layout.value("theme", Json()));
        read.theme(themes, config / "settings.json", out.settings.value("theme", Json()));
    }
    out.theme = completeTheme(out.theme);
    read.standardSounds(bundled / "sounds");
    read.sounds(fs::path(out.layoutDir) / (wanted + ".json"), out.layout.value("sounds", Json()));
    read.sounds(config / "settings.json", out.settings.value("sounds", Json()));

    std::ranges::sort(out.folders);
    const auto rest = std::ranges::unique(out.folders);
    out.folders.erase(rest.begin(), rest.end());
    return out;
}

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

}  // namespace

std::string writeLayout(const CatalogDirs& dirs, const std::string& id, const Json& layout) {
    const fs::path config = dirs.config, name = id + ".json";
    std::error_code ec;
    for (const fs::path& d : {fs::path(dirs.bundled), config})
        if (fs::exists(d / "layouts" / name, ec)) return "已经有名为 " + id + " 的 layout";
    const std::string file = (config / "settings.json").string(), added = (config / "layouts" / name).string();
    try {
        std::string settings = "{}\n";
        if (fs::exists(file, ec)) {
            if (!readJson(file).is_object()) throw FormatError("settings.json 应为一个对象");
            settings = readText(file).value_or("");
        }
        settings = withLayout(settings, id);  // 有错误时什么都不写
        if (const std::string error = writeText(added, layout.dump(2) + "\n"); !error.empty()) throw FormatError(error);
        if (const std::string error = writeText(file, settings); !error.empty()) {
            fs::remove(added, ec);  // 不留下没有用上的
            throw FormatError(error);
        }
        return {};
    } catch (const std::exception& e) {
        return std::string("没有保存：") + e.what();
    }
}

}  // namespace cerdr
