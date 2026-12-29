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
constexpr const char* kTitleBar = "panel.bar";

const std::set<std::string> kAreas = {"left", "main", "right", "top", "bottom"};

// 能取得 mod 的 git 仓库：不用没有加密的 http，也不接受 git 能执行命令的写法
bool isSource(const std::string& from) {
    return std::ranges::any_of(std::vector<std::string>{"https://", "ssh://", "git@", "file:///", "/", "~/"},
                               [&](const std::string& start) { return from.starts_with(start) && from.size() > start.size(); });
}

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

// mod 的选项的定义有错误时返回说明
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
            m.options = j.value("options", Json::object());
            if (const std::string wrong = optionsProblem(m.options); !wrong.empty()) throw FormatError("options 中的 " + wrong);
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

    // 列出一个目录中的 layout。正在使用的以外，写错了只在列表中说明
    void layouts(const fs::path& dir) {
        for (const fs::path& p : list(dir)) {
            std::error_code ec;
            const bool folder = fs::is_directory(p, ec);
            const fs::path file = folder ? p / "layout.json" : p;
            const std::string revision = folder ? watchTree(p) : "";
            if (folder ? !fs::exists(file, ec) : p.extension() != ".json") continue;
            const std::string id = (folder ? p.filename() : p.stem()).string();
            if (contents_.contains(id)) {
                problem(file, "已有名为 " + id + " 的 layout，忽略这一份");
                continue;
            }
            Layout& read = contents_[id];
            read.revision = revision;
            LayoutInfo l{id, id, file.string(), {}, {}, {}};
            try {
                read.content = layout(readJson(file), read.problems);
                for (const char* part : {"window", "workspace"})
                    if (read.content.contains(part)) placeImages(read.content[part], file.parent_path());
                l.title = text(read.content, "title", id);
                findMods(read.content, l);
            } catch (const std::exception& e) {
                l.problem = e.what();
            }
            out_.layouts.push_back(std::move(l));
        }
    }

    // 检查一个 layout 文件的内容，有错误而不能使用时抛出异常
    static Json layout(const Json& given, std::vector<std::string>& problems) {
        if (!given.is_object()) throw FormatError("应为一个对象");
        Json j = knownFields(ConfigFile::Layout, given, problems);
        for (const char* part : {"window", "workspace"})
            if (j.contains(part)) tree(j[part], part);
        for (const Json& e : j.value("toolbar", Json::array()))
            if (text(e, "function").empty() && text(e, "mod").empty())
                throw FormatError("toolbar 中的每一项都要写明 function 或 mod");
        for (const Json& e : j.value("panel", Json::array()))
            if ((text(e, "function").empty() && text(e, "mod").empty()) == text(e, "effect").empty())
                throw FormatError("panel 中的每一项都要写明 function、mod（标题栏）或者 effect（效果）");
        if (const auto mods = j.find("mods"); mods != j.end())
            for (auto it = mods->begin(); it != mods->end();) {
                const std::string id = it.key(), from = it->get<std::string>();
                const std::string wrong = id.empty() || fs::path(id).filename() != id || id.starts_with('.') ? "不能用作 mod 的名称"
                                          : !isSource(from) ? "应写明 git 仓库的地址，例如 https://…，可以加上 #子目录" : "";
                if (wrong.empty()) {
                    ++it;
                    continue;
                }
                problems.push_back("mods：" + id + " " + wrong);
                it = mods->erase(it);
            }
        return j;
    }

    // 使用名为 id 的 layout。没有时返回 false
    bool useLayout(const std::string& id) {
        const auto found = std::ranges::find(out_.layouts, id, &LayoutInfo::id);
        if (found == out_.layouts.end()) return false;
        const Layout& read = contents_[id];
        for (const std::string& p : read.problems) problem(found->file, p);
        // 没有写的部分与自带的 main 相同，因此 layout 可以只改变其中一部分
        if (const auto main = contents_.find("main"); main != contents_.end() && main->second.content.is_object())
            out_.layout.update(main->second.content);
        if (!found->problem.empty()) {
            problem(found->file, found->problem);
            if (old_.layoutId.empty()) return id != "main" && useLayout("main");
            // 改错了时继续用原来的
            out_.layout = old_.layout;
            out_.layoutId = old_.layoutId;
            out_.layoutFile = old_.layoutFile;
            out_.layoutRevision = old_.layoutRevision;
            return true;
        }
        for (const char* own : {"title", "mods"}) out_.layout.erase(own);
        out_.layout.update(read.content);
        out_.layoutId = id;
        out_.layoutFile = found->file;
        out_.layoutRevision = read.revision;
        return true;
    }

    // 切分树中图片的路径换成绝对的，这样用户调整和另存以后仍然有效
    static void placeImages(Json& node, const fs::path& folder) {
        if (const std::string image = text(node, "image"); !image.empty())
            node["image"] = (folder / expandHome(image)).lexically_normal().string();
        for (const char* layer : {"row", "column"})
            if (const auto it = node.find(layer); it != node.end())
                for (Json& child : *it) placeImages(child, folder);
    }
    // 找不到的图片只是不显示
    void images(const Json& node) {
        std::error_code ec;
        if (const std::string image = text(node, "image"); !image.empty() && !fs::is_regular_file(image, ec))
            problem(out_.layoutFile, "找不到图片 " + image);
        for (const char* layer : {"row", "column"})
            if (const auto it = node.find(layer); it != node.end())
                for (const Json& child : *it) images(child);
    }

    // 每个 mod 的图标和选项。依次看 mod 自己的，layout，用户为这个 layout 选用的，用户的设置，后面的优先。
    // own 是用户选用的样式所在的目录，安全模式下为空
    void styles(const fs::path& own, const fs::path& settings) {
        for (const Mod& m : out_.mods) {
            ModStyle& s = out_.styles[m.id];
            if (!m.icon.empty()) s.icon = (fs::path(m.dir) / m.icon).string();
            s.iconRevision = m.revision;
            s.options = m.options;
            for (Json& option : s.options) option["value"] = option["default"];
        }
        const auto each = [&](const fs::path& file, const Json& from, const std::string& revision, bool byUser, Json* kept) {
            for (const auto& [id, style] : from.items()) this->style(file, "styles：" + id + "：", id, style, revision, byUser, kept);
        };
        each(out_.layoutFile, out_.layout.value("styles", Json::object()), out_.layoutRevision, false, &out_.layoutStyles);
        if (own.empty()) return;
        watch(own);
        for (auto& [id, s] : out_.styles) s.earlier = earlier(own / ".old" / out_.layoutId / id);
        for (const fs::path& p : list(own / out_.layoutId)) {
            std::error_code ec;
            const fs::path file = p / "style.json";
            if (!fs::is_directory(p, ec)) continue;
            const std::string revision = watchTree(p);
            if (!fs::exists(file, ec)) continue;
            Json& style = out_.styleFiles[file.string()];
            try {
                style = known(ConfigFile::Style, file, readJson(file));
            } catch (const std::exception& e) {
                problem(file, e.what());
                const auto before = old_.styleFiles.find(file.string());
                style = before != old_.styleFiles.end() ? before->second : Json::object();
            }
            this->style(file, "", p.filename().string(), style, revision, true, &out_.layoutStyles);
        }
        each(settings, out_.settings.value("styles", Json::object()), "", true, nullptr);
    }

    // 收起来的样式，见 styles.cpp。只有 cerdr 自己会改动它们，因此不监视
    static std::vector<ModStyle::Earlier> earlier(const fs::path& dir) {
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
    void style(const fs::path& file, const std::string& where, const std::string& id, const Json& given,
               const std::string& revision, bool byUser, Json* kept) {
        const auto place = [&](const Json& path) {
            const fs::path p = (file.parent_path() / expandHome(path.get<std::string>())).lexically_normal();
            std::error_code ec;
            if (!fs::is_regular_file(p, ec)) throw FormatError("找不到文件 " + path.get<std::string>());
            return p.string();
        };
        const Mod* m = out_.mod(id);
        if (!m) {  // 先留着，装上以后生效
            std::vector<std::string> ids;
            for (const Mod& one : out_.mods) ids.push_back(one.id);
            if (const std::string near = nearName(id, ids); !near.empty() && !std::ranges::count(out_.installed, id))
                problem(file, "styles：没有安装 " + id + "，是不是 " + near);
            if (kept) (*kept)[id].update(given);
            return;
        }
        ModStyle& s = out_.styles[id];
        if (!given.empty()) s.from = !byUser ? "layout" : kept ? "user" : "settings";
        const auto attempt = [&](const std::string& name, const auto& change) {
            try {
                change();
            } catch (const std::exception& e) {
                problem(file, where + name + e.what());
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

    // 正在使用的 layout 的效果。roots 是存放 layout 的目录：效果必须在其中某个 layout 的文件夹里，
    // 这样文件有变化时能发现，也不会去查看一个很大的目录
    void effects(const std::vector<fs::path>& roots) {
        for (const Json& e : out_.layout.value("panel", Json::array())) {
            if (const Mod* m = out_.mod(text(e, "mod")); m && !m->canProvide(kTitleBar))
                problem(out_.layoutFile, "panel 中的 " + m->id + " 不是标题栏。只影响样子的写作 effect");
            const std::string path = text(e, "effect");
            if (path.empty()) continue;
            const fs::path file = fs::path(out_.besideLayout(path)).lexically_normal();
            Mod m;
            for (const fs::path& root : roots) {
                const fs::path inside = file.lexically_relative(root.lexically_normal());
                if (inside.empty() || *inside.begin() == ".." || std::distance(inside.begin(), inside.end()) < 2) continue;
                m.id = inside.string();
                m.dir = (root / *inside.begin()).string();
            }
            std::error_code ec;
            if (m.id.empty() || !fs::is_regular_file(file, ec)) {
                problem(out_.layoutFile, m.id.empty() ? "效果 " + path + " 应放在 layout 的文件夹中，见 docs/writing-mods.md" : "找不到效果 " + path);
                continue;
            }
            if (out_.mod(m.id)) continue;  // 写了两次
            m.title = "效果 " + m.id;
            m.main = file.lexically_relative(fs::path(m.dir).lexically_normal()).string();
            m.scope = "effect";
            m.revision = watchTree(m.dir);
            out_.mods.push_back(std::move(m));
        }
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
    struct Layout {
        Json content;  // 不能使用时为空
        std::vector<std::string> problems;
        std::string revision;  // 见 CatalogData::layoutRevision
    };

    // 用到哪些 mod，有没有安装。mods 中列出的都算用到。mod.json 有错误的算作已经安装，另有说明
    void findMods(const Json& layout, LayoutInfo& out) const {
        const auto need = [&](const std::string& id) -> LayoutInfo::Missing* {
            if (std::ranges::count(out_.installed, id)) {
                if (!std::ranges::count(out.installed, id)) out.installed.push_back(id);
                return nullptr;
            }
            if (id.empty() || out_.mod(id)) return nullptr;
            const auto it = std::ranges::find(out.missing, id, &LayoutInfo::Missing::mod);
            return it != out.missing.end() ? &*it : &out.missing.emplace_back(LayoutInfo::Missing{id, {}, {}});
        };
        const auto usedIn = [&](const std::string& part, const std::string& function, const std::string& id) {
            const LayoutInfo::Missing::Place place{part, function};
            if (auto* m = need(id); m && !std::ranges::count(m->places, place)) m->places.push_back(place);
        };
        for (const char* part : {"window", "workspace"})
            if (layout.contains(part)) {
                Arrangement a = Arrangement::read(layout[part]);
                for (const Arrangement::Slot* s : a.slots()) usedIn(part, s->function, s->mod);
            }
        for (const char* part : {"panel", "toolbar"})
            for (const Json& e : layout.value(part, Json::array())) usedIn(part, text(e, "function"), text(e, "mod"));
        for (const auto& [id, from] : layout.value("mods", Json::object()).items())
            if (auto* m = need(id)) m->from = from.get<std::string>();
    }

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
    std::map<std::string, Layout> contents_;  // out_.layouts 中每一个的内容
};

}  // namespace

bool Mod::canProvide(const std::string& function) const {
    return std::ranges::find(provides, function) != provides.end();
}

const Mod* CatalogData::mod(const std::string& id) const {
    const auto it = std::ranges::find(mods, id, &Mod::id);
    return it != mods.end() ? &*it : nullptr;
}

std::string CatalogData::besideLayout(const std::string& path) const {
    return (fs::path(layoutFile).parent_path() / expandHome(path)).string();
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
    }

    const std::string wanted = safe ? "main" : text(out.settings, "layout", "main");
    read.layouts(bundled / "layouts");
    if (!safe) read.layouts(config / "layouts");
    if (!read.useLayout(wanted)) {
        read.problem(config / "settings.json", "找不到名为 " + wanted + " 的 layout");
        read.useLayout("main");
    }
    read.effects({bundled / "layouts", config / "layouts"});
    for (const char* part : {"window", "workspace"}) read.images(out.layout[part]);
    read.styles(safe ? fs::path() : config / "styles", config / "settings.json");
    if (safe) {
        out.layoutId.clear();
        for (LayoutInfo& l : out.layouts) l.missing.clear();
    }
    // 没有工具栏的 layout 自动补上，保证总能打开任何 mod
    Json& window = out.layout["window"];
    const auto isToolbar = [&](const std::string& function, const std::string& mod) {
        const Mod* m = out.mod(mod);
        return function == kToolbar || (m && m->canProvide(kToolbar));
    };
    Arrangement a = Arrangement::read(window);
    if (std::ranges::none_of(a.slots(), [&](const auto* s) { return isToolbar(s->function, s->mod); }))
    {
        Json whole = {{"column", Json::array({{{"function", kToolbar}, {"size", 34}}, Json(window)})}};
        for (const char* name : {"image", "fit"})  // 仍在整个窗口的后面
            if (const auto it = window.find(name); it != window.end()) {
                whole[name] = *it;
                whole["column"][1].erase(name);
            }
        window = std::move(whole);
    }

    read.mergeTriggers(safe ? fs::path() : config / "triggers.json", bundled / "triggers.json");
    read.newMenu(config / "settings.json", safe);
    read.worktreeFolder(config / "settings.json");
    // 后面的优先：自带的，layout，用户的设置
    std::vector<fs::path> themes{bundled / "themes"};
    if (!safe) themes.insert(themes.begin(), config / "themes");  // 可以复制自带的 dark 来修改
    read.theme(themes, bundled / "themes", "dark");
    if (!safe) {  // 主题写得看不清时，用安全模式恢复
        read.watch(config / "themes");
        read.theme(themes, out.layoutFile, out.layout.value("theme", Json()));
        read.theme(themes, config / "settings.json", out.settings.value("theme", Json()));
    }
    out.theme = completeTheme(out.theme);
    read.standardSounds(bundled / "sounds");
    read.sounds(out.layoutFile, out.layout.value("sounds", Json()));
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
