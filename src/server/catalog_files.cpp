#include "server/catalog_files.h"

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>

#include "common/language.h"
#include "common/paths.h"
#include "common/say.h"
#include "server/arrangement.h"
#include "server/config_reader.h"
#include "server/fields.h"
#include "server/interface_version.h"
#include "server/layout_options.h"
#include "server/style_files.h"
#include "server/text_file.h"
#include "server/themes.h"

namespace fs = std::filesystem;

namespace cerdr {
namespace {

constexpr const char* kToolbar = "mod.bar";
constexpr const char* kTitleBar = "panel.bar";

const std::set<std::string> kAreas = {"left", "main", "right", "top", "bottom"};

// 能取得 mod 的 git 仓库：不用没有加密的 http，也不接受 git 能执行命令的写法
bool isSource(const std::string& from) {
    return std::ranges::any_of(std::vector<std::string>{"https://", "ssh://", "git@", "file:///", "/", "~/"},
                               [&](const std::string& start) { return from.starts_with(start) && from.size() > start.size(); });
}

void check(const std::string& value, const std::set<std::string>& allowed, const char* key) {
    if (!allowed.contains(value)) throw FormatError(say("{} 不能是 {}", key, value));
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
            throw FormatError(say("快捷键 {} 中有多个按键", written));
    }
    const bool function = key.size() > 1 && key[0] == 'f' && key.find_first_not_of("0123456789", 1) == key.npos;
    if (key.size() != 1 && !function && !kNames.contains(key)) throw FormatError(say("不认识快捷键 {}", written));
    // 否则会妨碍输入文字
    if (!function && !held.contains("ctrl") && !held.contains("alt") && !held.contains("meta"))
        throw FormatError(say("快捷键 {} 需要 Ctrl、Alt 或 Meta", written));
    std::string name;
    for (const auto& m : kMods)
        if (held.contains(m)) name += m + '+';
    return name + key;
}

class Reader : public ConfigReader {
    struct Layout {
        Json content;  // 不能使用时为空
        std::vector<std::string> problems;
        std::string revision;  // 见 CatalogData::layoutRevision
        Json options = Json::array();  // 见 CatalogData::layoutOptions
        fs::path optionsFile;          // 用户选的参数
        std::vector<std::string> optionProblems;
        std::set<std::string> images;  // 用到的图片，包括现在没有选的
    };

public:
    // language 见 CatalogDirs，own 是 cerdr 自己的译文
    Reader(const CatalogData& previous, CatalogData& out, std::string language, const fs::path& bundled)
        : ConfigReader(previous, out), language_(std::move(language)), own_(ConfigReader::texts(bundled, language_)) {}

    Json texts(const fs::path& dir) { return ConfigReader::texts(dir, language_); }
    const Json& own() const { return own_; }

    void functions(const fs::path& dir, bool bundled) { functions(dir, dir, texts(dir), bundled); }
    void functions(const fs::path& root, const fs::path& dir, const Json& texts, bool bundled) {
        for (const fs::path& p : list(dir)) {
            std::error_code ec;
            if (fs::is_directory(p, ec)) {
                if (p.filename() != "i18n") functions(root, p, texts, bundled);
                continue;
            }
            if (p.extension() != ".json") continue;
            const std::string id = p.lexically_relative(root).replace_extension().string();
            Json f;
            try {
                f = known(ConfigFile::Function, p, readJson(p));
                if (required(f, "id") != id) throw FormatError(say("id 应与文件名相同，写作 {}", id));
                if (num(f, "version", 0) < 1) throw FormatError(say("缺少 version"));
                required(f, "title");
                required(f, "description");
                if (!f.contains("input")) throw FormatError(say("缺少 input"));
                for (const char* part : {"input", "output"})
                    if (f.contains(part))
                        if (const std::string wrong = fieldsProblem(f[part]); !wrong.empty())
                            throw FormatError(say("{} 中的 {}", part, wrong));
            } catch (const std::exception& e) {
                problem(p, e.what());
                if (const auto it = old_.functions.find(id); it != old_.functions.end()) out_.functions.insert(*it);
                if (const auto it = old_.originals.find(id); it != old_.originals.end()) out_.originals.insert(*it);
                continue;
            }
            const auto [it, isNew] = out_.originals.try_emplace(id, f, bundled);  // 比较原文，各处的译文可能不同
            if (!isNew && it->second.definition != f) problem(p, say("功能 {} 已有不同的定义，忽略这一份", id));
            translate(f, texts);
            out_.functions.try_emplace(id, std::move(f));
        }
    }

    void mod(const fs::path& dir, bool bundled) {
        Mod m;
        const std::string id = dir.filename().string();
        try {
            const Json given = readJson(dir / "mod.json");
            // 其中的文件已经换成不能用的，因此也不继续使用原来的
            if (const std::string wrong = interfaceProblem(given); !wrong.empty()) {
                problem(dir / "mod.json", wrong);
                watchTree(dir);
                return;
            }
            Json j = known(ConfigFile::Mod, dir / "mod.json", given);
            m.texts = texts(dir);
            translate(j, m.texts);
            m.id = required(j, "id");
            if (m.id != id) throw FormatError(say("id 应与目录名相同，写作 {}", id));
            if (id == CatalogData::kControls) throw FormatError(say("controls 是公用控件的名称，mod 不能使用"));
            m.title = required(j, "title");
            m.description = text(j, "description");
            m.languages = languages(j.value("languages", Json::array()));
            m.main = m.languages.empty() ? required(j, "main") : text(j, "main");
            m.icon = text(j, "icon");
            m.plugin = text(j, "plugin");
            // 也是 QML 模块的名称。不能遮住 Qt 和 cerdr 自己的模块
            if (!m.plugin.empty() && (!std::regex_match(m.plugin, std::regex("[A-Z][A-Za-z0-9_]*")) ||
                                      m.plugin.starts_with("Qt") || m.plugin.starts_with("Cerdr")))
                throw FormatError(say("plugin 应为大写字母开头的模块名，不能以 Qt 或 Cerdr 开头"));
            for (const Mod& other : out_.mods)
                if (!m.plugin.empty() && other.plugin == m.plugin) throw FormatError(say("plugin 与 {} 的重名", other.id));
            m.area = text(j, "area");
            m.scope = text(j, "scope");
            check(m.area, kAreas, "area");
            check(m.scope, {"workspace", "window", "panel"}, "scope");
            m.provides = j.value("provides", std::vector<std::string>{});
            if (!m.hasInterface() && !m.provides.empty()) throw FormatError(say("没有 main，不能提供功能"));
            m.multiple = flag(j, "multiple");
            m.options = j.value("options", Json::object());
            if (const std::string wrong = optionsProblem(m.options); !wrong.empty()) throw FormatError(say("options 中的 {}", wrong));
            m.parts = j.value("parts", Json::object());
            if (const std::string wrong = partsProblem(m.parts, out_.controls.parts); !wrong.empty()) throw FormatError(say("parts 中的 {}", wrong));
            const Json& least = j["minimum"];
            m.minWidth = real(least, "width", 0);
            m.minHeight = real(least, "height", 0);
            m.minColumns = num(least, "columns", 0);
            m.minRows = num(least, "rows", 0);
            m.bundled = bundled;
            m.dir = dir.string();
            if (m.hasInterface() && !fs::exists(dir / m.main)) throw FormatError(say("找不到 {}", m.main));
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
        if (out_.mod(id)) return problem(dir / "mod.json", say("已有名为 {} 的 mod，忽略这一份", id));
        functions(dir / "functions", dir / "functions", m.texts, bundled);
        triggers(dir / "triggers.json");
        out_.mods.push_back(std::move(m));
    }

    static Json languages(const Json& given) {
        for (const Json& l : given) {
            const auto wrong = [id = required(l, "id")](const std::string& what) { return FormatError(say("languages 中的 {}：{}", id, what)); };
            const Json extensions = l.value("extensions", Json::array());
            if (extensions.empty() || std::ranges::any_of(extensions, [](const Json& e) { return !e.get<std::string>().starts_with('.'); }))
                throw wrong(say("extensions 应写明文件名的结尾，例如 .cpp"));
            if (l.value("server", Json::array()).empty()) throw wrong(say("缺少 server"));
        }
        return given;
    }

    // 列出一个目录中的 layout。正在使用的以外，写错了只在列表中说明。chosen 是用户为各个 layout 选的参数所在的目录
    void layouts(const fs::path& dir, const fs::path& chosen) {
        const Json shared = texts(dir);
        for (const fs::path& p : list(dir)) {
            std::error_code ec;
            const bool folder = fs::is_directory(p, ec);
            const fs::path file = folder ? p / "layout.json" : p;
            const std::string revision = folder ? watchTree(p) : "";
            if (folder ? !fs::exists(file, ec) : p.extension() != ".json") continue;
            const std::string id = (folder ? p.filename() : p.stem()).string();
            if (contents_.contains(id)) {
                problem(file, say("已有名为 {} 的 layout，忽略这一份", id));
                continue;
            }
            Layout& read = contents_[id];
            read.revision = revision;
            LayoutInfo l{id, id, file.string(), {}, {}, {}};
            try {
                read.content = chosenOne(file, chosen.empty() ? fs::path() : chosen / id / CatalogData::kOptionsFile, folder ? texts(p) : shared, read);
                l.title = text(read.content, "title", id);
                findMods(read.content, l);
            } catch (const std::exception& e) {
                l.problem = e.what();
            }
            out_.layouts.push_back(std::move(l));
        }
    }

    // 按用户选的参数，得到一份普通的 layout。其余的组合也检查，这样改变参数时不会突然不能用
    Json chosenOne(const fs::path& file, const fs::path& chosen, const Json& texts, Layout& out) {
        const Json given = readJson(file);
        if (const std::string wrong = interfaceProblem(given); !wrong.empty()) throw FormatError(wrong);
        const Json options = given.is_object() ? given.value("options", Json::object()) : Json::object();
        if (const std::string wrong = layoutOptionsProblem(options); !wrong.empty()) throw FormatError(say("options 中的 {}", wrong));
        Json written = Json::object();
        std::error_code ec;
        if (!chosen.empty() && !options.empty() && fs::exists(chosen, ec)) {
            out.optionsFile = chosen;
            try {
                written = readJson(chosen);
                if (!written.is_object()) throw FormatError(say("应为一个对象"));
            } catch (const std::exception& e) {
                out.optionProblems.push_back(e.what());
                written = Json::object();
            }
        }
        const Json values = optionValues(options, written, out.optionProblems);
        Json content;
        for (const Json& one : optionCases(given, values)) {
            const bool now = content.is_null();
            std::vector<std::string> problems;
            try {
                Json j = layout(chosenLayout(given, one), problems);
                for (const char* part : {"window", "workspace"})
                    if (j.contains(part)) placeImages(j[part], file.parent_path(), out.images);
                if (now) content = std::move(j);
            } catch (const std::exception& e) {
                throw FormatError(now ? e.what() : say("{} 时，{}", caseName(one, values), e.what()));
            }
            for (const std::string& p : problems)
                if (!std::ranges::contains(out.problems, p)) out.problems.push_back(p);
        }
        translate(content, texts);
        for (const std::string& name : optionNames(file, options)) {
            Json o = options[name];
            if (text(o, "type") != "string") o.erase("values");  // 只有几选一有
            translate(o, texts);
            for (const Json& v : o.value("values", Json::array())) o["texts"].push_back(text(texts, v.get<std::string>().c_str(), v.get<std::string>()));
            o.update({{"id", name}, {"value", values[name]}});
            out.options.push_back(std::move(o));
        }
        return content;
    }

    // 按文件中的次序，这也是界面上的次序。Json 按名称排列，因此另外读一遍
    static std::vector<std::string> optionNames(const fs::path& file, const Json& options) {
        std::vector<std::string> names;
        if (options.empty()) return names;
        const auto all = nlohmann::ordered_json::parse(readText(file.string()).value_or(""), nullptr, false, true);
        if (all.is_object() && all.contains("options"))
            for (const auto& [name, _] : all["options"].items())
                if (options.contains(name)) names.push_back(name);
        return names;
    }

    // 检查一个 layout 文件的内容，有错误而不能使用时抛出异常
    static Json layout(const Json& given, std::vector<std::string>& problems) {
        if (!given.is_object()) throw FormatError(say("应为一个对象"));
        Json j = knownFields(ConfigFile::Layout, given, problems);
        for (const char* part : {"window", "workspace"})
            if (j.contains(part)) tree(j[part], part);
        for (const Json& e : j.value("toolbar", Json::array()))
            if (text(e, "function").empty() && text(e, "mod").empty())
                throw FormatError(say("toolbar 中的每一项都要写明 function 或 mod"));
        for (const Json& e : j.value("panel", Json::array()))
            if ((text(e, "function").empty() && text(e, "mod").empty()) == text(e, "effect").empty())
                throw FormatError(say("panel 中的每一项都要写明 function、mod（标题栏）或者 effect（效果）"));
        if (const auto mods = j.find("mods"); mods != j.end())
            for (auto it = mods->begin(); it != mods->end();) {
                const std::string id = it.key(), from = it->get<std::string>();
                const std::string wrong = id.empty() || fs::path(id).filename() != id || id.starts_with('.') ? say("不能用作 mod 的名称")
                                          : !isSource(from) ? say("应写明 git 仓库的地址，例如 https://…，可以加上 #子目录") : "";
                if (wrong.empty()) {
                    ++it;
                    continue;
                }
                problems.push_back(say("mods：{} {}", id, wrong));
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
        for (const std::string& p : read.optionProblems) problem(read.optionsFile, p);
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
            out_.layoutOptions = old_.layoutOptions;
            return true;
        }
        for (const char* own : {"title", "mods"}) out_.layout.erase(own);
        out_.layout.update(read.content);
        out_.layoutId = id;
        out_.layoutFile = found->file;
        out_.layoutRevision = read.revision;
        out_.layoutOptions = read.options;
        std::error_code ec;
        for (const std::string& image : read.images)  // 找不到的图片只是不显示
            if (!fs::is_regular_file(image, ec)) problem(found->file, say("找不到图片 {}", image));
        return true;
    }

    // 切分树中图片的路径换成绝对的，这样用户调整和另存以后仍然有效。found 是其中的全部图片
    static void placeImages(Json& node, const fs::path& folder, std::set<std::string>& found) {
        if (const std::string image = text(node, "image"); !image.empty()) {
            const std::string path = (folder / expandHome(image)).lexically_normal().string();
            node["image"] = path;
            found.insert(path);
        }
        for (const char* layer : {"row", "column"})
            if (const auto it = node.find(layer); it != node.end())
                for (Json& child : *it) placeImages(child, folder, found);
    }

    // 正在使用的 layout 的效果。roots 是存放 layout 的目录：效果必须在其中某个 layout 的文件夹里，
    // 这样文件有变化时能发现，也不会去查看一个很大的目录
    void effects(const std::vector<fs::path>& roots) {
        for (const Json& e : out_.layout.value("panel", Json::array())) {
            if (const Mod* m = out_.mod(text(e, "mod")); m && !m->canProvide(kTitleBar))
                problem(out_.layoutFile, say("panel 中的 {} 不是标题栏。只影响样子的写作 effect", m->id));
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
                problem(out_.layoutFile, m.id.empty() ? say("效果 {} 应放在 layout 的文件夹中，见 docs/writing-mods.md", path) : say("找不到效果 {}", path));
                continue;
            }
            if (out_.mod(m.id)) continue;  // 写了两次
            m.title = say("效果 {}", m.id);
            m.main = file.lexically_relative(fs::path(m.dir).lexically_normal()).string();
            m.scope = "effect";
            const Json options = e.value("options", Json::object());
            for (const auto& [name, v] : options.items()) {
                const std::string type = v.is_boolean() ? "bool" : v.is_number() ? "number" : !v.is_string() ? "" : isColor(v.get<std::string>()) ? "color" : "string";
                if (type.empty()) problem(out_.layoutFile, say("效果 {} 的 options 中，{} 应为文字、数字、true 或 false", path, name));
                else m.options[name] = {{"type", type}, {"default", v}};
            }
            m.revision = watchTree(m.dir);
            out_.mods.push_back(std::move(m));
        }
    }

    // 用切分树表示的摆放方式
    static void tree(const Json& j, const std::string& part) {
        try {
            Arrangement a = Arrangement::read(j);
            const auto contents = std::ranges::count_if(a.slots(), [](const auto* s) { return s->content; });
            if (part == "window" && contents != 1) throw FormatError(say("应当有一处 content，用来显示工作区"));
            if (part != "window" && contents != 0) throw FormatError(say("不能有 content"));
        } catch (const std::exception& e) {
            throw FormatError(say("{}：{}", part, e.what()));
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
            if (!all.is_array()) throw FormatError(say("应为一个数组"));
        } catch (const std::exception& e) {
            problem(file, e.what());
            if (const auto it = old_.triggerFiles.find(file.string()); it != old_.triggerFiles.end()) rules = it->second;
            return;
        }
        for (std::size_t i = 0; i < all.size(); ++i) {
            try {
                const Json t = known(ConfigFile::Trigger, file, all[i], say("第 {} 条：", i + 1));
                std::string on = required(t, "on");
                if (on.starts_with("key:"))
                    on = "key:" + keyName(on.substr(4));
                else
                    check(on, {"button", "click.path", "click.folder", "click.url"}, "on");
                // call 为 null 表示不使用这个快捷键，交给面板处理
                if (!t.contains("call") || (!t["call"].is_null() && text(t, "call").empty())) throw FormatError(say("缺少 call"));
                rules.push_back({{"on", on}, {"call", t["call"]}, {"input", t.value("input", Json::object())},
                                 {"match", text(t, "match")}});
            } catch (const std::exception& e) {
                problem(file, say("第 {} 条：{}", i + 1, e.what()));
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
                    problem(file, say("快捷键 {} 已经用于其它功能，这一条不生效", on.substr(4)));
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
        const Json normal = Json::array({{{"title", text(own_, "终端", "终端")}}});
        Json menu = Json::array();
        for (const Json& e : out_.settings.value("newMenu", Json::array())) {
            const std::string title = text(e, "title"), id = text(e, "mod");
            const Mod* m = out_.mod(id);
            if (title.empty())
                problem(file, say("newMenu 中的每一项都要有 title"));
            else if (!id.empty() && !m && !safe)
                problem(file, say("newMenu 中的“{}”：没有安装名为 {} 的 mod", title, id));
            else if (m && !m->inWorkspace())
                problem(file, m->hasInterface() ? say("newMenu 中的“{}”：{} 是窗口框架的一部分，不能作为工作区的主体", title, id)
                                                 : say("newMenu 中的“{}”：{} 没有界面，不能作为工作区的主体", title, id));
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
            else problem(file, say("找不到名为 {} 的主题", base));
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
            else problem(file, say("sounds 中的 {}：没有文件 {}", state, sound.string()));
        }
    }

    void checkLanguage(const fs::path& file) {
        const std::string language = text(out_.settings, "language", "zh");
        if (isLanguage(language)) return;
        problem(file, say("language 不能是 {}，应为语言的编号，例如 en", language));
        out_.settings.erase("language");
    }

    void worktreeFolder(const fs::path& file) {
        const auto it = out_.settings.find("worktreeFolder");
        if (it == out_.settings.end() || expandHome(it->get<std::string>()).starts_with('/')) return;
        problem(file, say("worktreeFolder 应为绝对路径，或者以 ~/ 开头"));
        out_.settings.erase(it);
    }

private:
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
        const Json mods = layout.value("mods", Json::object());
        for (const auto& [id, from] : mods.items())
            if (auto* m = need(id)) m->from = from.get<std::string>();
    }

    Json rightTheme(const fs::path& file, Json theme) {
        const auto it = theme.find("terminalColors");
        if (it == theme.end() || it->size() == 16) return theme;
        problem(file, say("terminalColors 应有 16 种颜色，现在有 {} 种", it->size()));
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
            if (theme.erase("base")) problem(p, say("主题文件中不能写 base，它只用在 layout 和设置中"));
        } catch (const std::exception& e) {
            problem(p, e.what());
            const auto before = old_.themeFiles.find(id);
            theme = before != old_.themeFiles.end() ? before->second : Json::object();
        }
        return out_.themeFiles[id] = std::move(theme);
    }

    std::string standardSound(const std::string& state) const {
        return (sounds_ / (state == "done" || state == "notice" ? "done.wav" : "blocked.wav")).string();
    }

    std::string language_;
    Json own_;
    fs::path sounds_;  // 自带的声音所在的目录
    std::map<std::string, Layout> contents_;  // out_.layouts 中每一个的内容
};

}  // namespace

CatalogData readCatalog(const CatalogDirs& dirs, const CatalogData& previous, bool safe, const std::string& layout) {
    CatalogData out;
    const fs::path bundled = dirs.bundled, config = dirs.config;
    Reader read(previous, out, dirs.language, bundled);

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
    read.functions(bundled / "functions", true);

    Json controls = readJson(bundled / "controls.json");
    translate(controls, read.own());
    out.controls.id = CatalogData::kControls;
    out.controls.title = text(controls, "title");
    out.controls.parts = controls.value("parts", Json::object());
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
        read.functions(config / "functions", false);
    }

    const std::string wanted = safe ? "main" : !layout.empty() ? layout : text(out.settings, "layout", "main");
    const fs::path chosen = safe ? fs::path() : config / "styles";
    read.layouts(bundled / "layouts", chosen);
    if (!safe) read.layouts(config / "layouts", chosen);
    if (!read.useLayout(wanted)) {
        read.problem(config / "settings.json", say("找不到名为 {} 的 layout", wanted));
        read.useLayout("main");
    }
    read.effects({bundled / "layouts", config / "layouts"});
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
    read.checkLanguage(config / "settings.json");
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
    readStyles(read, safe ? fs::path() : config / "styles", config / "settings.json");  // 其中可以写主题中颜色的名称
    read.standardSounds(bundled / "sounds");
    read.sounds(out.layoutFile, out.layout.value("sounds", Json()));
    read.sounds(config / "settings.json", out.settings.value("sounds", Json()));

    std::ranges::sort(out.folders);
    const auto rest = std::ranges::unique(out.folders);
    out.folders.erase(rest.begin(), rest.end());
    return out;
}

}  // namespace cerdr
