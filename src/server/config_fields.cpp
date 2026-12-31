#include "server/config_fields.h"

#include <algorithm>
#include <map>
#include <numeric>
#include <optional>

#include "common/say.h"
#include "server/themes.h"

namespace cerdr {
namespace {

// type 是 string、bool、number、color、object、null 或者 kTables 中的一张表，加 [] 表示数组，加 {} 表示
// 名称由用户取、内容都是这一种的对象，用 | 分开几种都可以的
struct Field {
    std::string name, type;
    Json standard = nullptr;  // 没有写时使用的，为空时没有默认值
};
using Fields = std::vector<Field>;

const std::map<std::string, Fields>& tables() {
    static const std::map<std::string, Fields> kTables = {
        {"mod",
         {{"id", "string"},
          {"cerdr", "string"},  // 按哪一版接口编写，见 interface_version
          {"title", "string"},
          {"description", "string"},
          {"main", "string"},
          {"icon", "string"},
          {"plugin", "string"},
          {"provides", "string[]"},
          {"area", "string", "right"},
          {"scope", "string", "workspace"},
          {"multiple", "bool", false},
          {"options", "object"},
          {"parts", "object"},
          {"languages", "language[]"},
          {"minimum", "minimum", Json::object()}}},
        // 语言支持：哪些文件用哪个语言服务器，见 docs/mod-design.md 第 4 节“代码编辑器与语言支持”
        {"language",
         {{"id", "string"},
          {"extensions", "string[]"},
          {"server", "string[]"},
          {"needs", "string[]"},
          {"unbuilt", "string"},
          {"unbuiltSign", "string"},
          {"install", "string"}}},
        {"minimum", {{"width", "number", 320}, {"height", "number", 240}, {"columns", "number"}, {"rows", "number"}}},

        // 没有写的部分与自带的 main 相同
        {"layout", {{"cerdr", "string"}, {"title", "string"}, {"window", "place"}, {"workspace", "place"}, {"panel", "cover[]"}, {"toolbar", "button[]"},
                    {"theme", "string|theme"}, {"sounds", "bool|sounds"}, {"mods", "string{}"}, {"styles", "style{}"},
                    {"options", "object"}}},  // 参数，见 layout_options
        // 一个 mod 的样子。也是用户为一个 layout 选用的样式文件的内容
        // options 按 mod 的定义检查，parts 中能写什么见 style_files
        {"style", {{"icon", "string"}, {"options", "object"}, {"parts", "object"}}},
        {"place",
         {{"row", "place[]"},
          {"column", "place[]"},
          {"function", "string"},
          {"mod", "string"},
          {"content", "bool"},
          {"other", "bool|string"},
          {"open", "bool|number"},
          {"input", "object"},
          {"together", "string"},
          {"size", "number"},
          {"width", "number"},
          {"height", "number"},
          {"line", "bool"},
          {"image", "string"},
          {"fit", "string"}}},
        {"cover", {{"function", "string"}, {"mod", "string"}, {"effect", "string"}, {"options", "object"}}},
        {"button", {{"function", "string"}, {"mod", "string"}, {"icon", "string"}}},

        {"settings",
         {{"layout", "string", "main"},
          {"language", "string"},  // 界面的语言，例如 en。没有写时跟随系统
          {"newMenu", "choice[]"},
          {"worktreeFolder", "string"},
          {"theme", "string|theme"},
          {"sounds", "bool|sounds"},
          {"focus", "=click|=hover"},  // 键盘给哪个面板：单击的，或者鼠标所在的
          {"styles", "style{}"}}},
        {"choice", {{"title", "string"}, {"command", "string"}, {"mod", "string"}, {"input", "object"}}},
        // layout、设置和主题文件都能写。颜色的名称与 Cerdr.theme 中的相同，没有写的由 themes 推算
        {"theme",
         {{"base", "string"},
          {"background", "color"},
          {"text", "color"},
          {"accent", "color"},
          {"canvas", "color"},
          {"sidebar", "color"},
          {"popup", "color"},
          {"input", "color"},
          {"raised", "color"},
          {"hover", "color"},
          {"selected", "color"},
          {"accentBackground", "color"},
          {"noticeBackground", "color"},
          {"warningBackground", "color"},
          {"addedBackground", "color"},
          {"removedBackground", "color"},
          {"textStrong", "color"},
          {"textDim", "color"},
          {"textNote", "color"},
          {"border", "color"},
          {"icon", "color"},
          {"scrollbar", "color"},
          {"working", "color"},
          {"waiting", "color"},
          {"done", "color"},
          {"error", "color"},
          {"terminalBackground", "color"},
          {"terminalText", "color"},
          {"terminalCursor", "color"},
          {"terminalSelection", "color"},
          {"terminalColors", "color[]"},
          {"terminalFont", "string"},
          {"terminalFontSize", "number"},
          {"fontSize", "number"},
          {"gap", "number"},
          {"radius", "number"}}},
        // 状态的名称。layout 和设置都能写
        {"sounds",
         {{"done", "bool|string"}, {"blocked", "bool|string"}, {"error", "bool|string"}, {"notice", "bool|string"}}},

        {"trigger", {{"on", "string"}, {"match", "string"}, {"call", "string|null"}, {"input", "object"}}},
        {"function",
         {{"id", "string"},
          {"version", "number"},
          {"title", "string"},
          {"description", "string"},
          {"input", "object"},
          {"output", "object"},
          {"agent", "bool"},
          {"builtin", "bool"},
          {"confirm", "bool"}}},
    };
    return kTables;
}

// 改过的名称：表，原来的名称，现在怎样写
struct Renamed {
    const char *table, *old, *now;
};
constexpr Renamed kRenamed[] = {
    {"mod", "placement", later("已经改名为 area")},
    {"mod", "background", later("已经去掉")},
    {"mod", "bar", later("已经去掉，有几个面板时都显示标题栏")},
    {"place", "area", later("已经去掉，位置用 row 和 column 表示")},
    {"layout", "placements", later("已经去掉，写在 workspace 中")},
    {"settings", "fontFamily", later("已经改为 theme 中的 terminalFont")},
    {"settings", "fontSize", later("已经改为 theme 中的 terminalFontSize")},
};

// 要改几个字母才相同，相邻的两个写反了只算一处
std::size_t distance(const std::string& a, const std::string& b) {
    std::vector<std::vector<std::size_t>> d(a.size() + 1, std::vector<std::size_t>(b.size() + 1));
    for (std::size_t i = 0; i <= a.size(); ++i) d[i][0] = i;
    std::iota(d[0].begin(), d[0].end(), 0);
    const auto same = [](char x, char y) { return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y)); };
    for (std::size_t i = 1; i <= a.size(); ++i)
        for (std::size_t j = 1; j <= b.size(); ++j) {
            d[i][j] = std::min({d[i - 1][j] + 1, d[i][j - 1] + 1, d[i - 1][j - 1] + !same(a[i - 1], b[j - 1])});
            if (i > 1 && j > 1 && same(a[i - 1], b[j - 2]) && same(a[i - 2], b[j - 1])) d[i][j] = std::min(d[i][j], d[i - 2][j - 2] + 1);
        }
    return d[a.size()][b.size()];
}

}  // namespace

std::string nearName(const std::string& written, const std::vector<std::string>& known) {
    const auto near = std::ranges::min_element(known, {}, [&](const std::string& name) { return distance(name, written); });
    return near != known.end() && distance(*near, written) <= std::min<std::size_t>(2, (std::max<std::size_t>(written.size(), 1) - 1) / 2) ? *near : "";
}

namespace {

// 为什么不能写这个名称
std::string strange(const std::string& table, const std::string& name) {
    for (const Renamed& r : kRenamed)
        if (table == r.table && name == r.old) return name + " " + sayText(r.now);
    const Fields& fields = tables().at(table);
    std::vector<std::string> names;
    std::string all;
    for (const Field& f : fields) {
        names.push_back(f.name);
        all += (all.empty() ? "" : sayText("、")) + f.name;
    }
    if (const std::string near = nearName(name, names); !near.empty()) return say("不认识 {}，是不是 {}", name, near);
    return say("不认识 {}，可以写的有 {}", name, all);
}

class Checker {
public:
    explicit Checker(std::vector<std::string>& problems) : problems_(problems) {}

    // where 说明在什么地方，例如“theme：”
    Json object(const std::string& table, const Json& given, const std::string& where) {
        const Fields& fields = tables().at(table);
        Json out = Json::object();
        for (const auto& [name, v] : given.items()) {
            const auto f = std::ranges::find(fields, name, &Field::name);
            if (f == fields.end()) {
                problems_.push_back(where + strange(table, name));
                continue;
            }
            if (auto value = check(f->type, v, where + name)) out[name] = std::move(*value);
        }
        for (const Field& f : fields)
            if (!f.standard.is_null() && !out.contains(f.name))
                out[f.name] = tables().contains(f.type) ? object(f.type, f.standard, "") : f.standard;
        return out;
    }

private:
    static bool fits(const std::string& type, const Json& v) {
        if (type.ends_with("[]")) return v.is_array();
        if (type.starts_with('=')) return v == type.substr(1);  // 只能写这一个
        if (type == "string") return v.is_string();
        if (type == "bool") return v.is_boolean();
        if (type == "number") return v.is_number();
        if (type == "null") return v.is_null();
        if (type == "color") return v.is_string() && isColor(v.get<std::string>());
        return v.is_object();
    }
    static std::string nameOf(const std::string& type) {
        static const std::map<std::string, const char*> kNames = {
            {"string", later("文字")}, {"bool", later("true 或 false")}, {"number", later("数字")}, {"null", "null"},
            {"color", later("颜色，例如 #1e1e1e")}};
        if (type.ends_with("[]")) return say("数组");
        if (type.starts_with('=')) return say("“{}”", type.substr(1));
        const auto it = kNames.find(type);
        return it != kNames.end() ? sayText(it->second) : say("一个对象");
    }

    // 类型不对时说明原因，返回空
    std::optional<Json> check(const std::string& type, const Json& v, const std::string& where) {
        std::string expected;
        for (std::size_t from = 0; from <= type.size();) {
            const std::size_t end = std::min(type.find('|', from), type.size());
            const std::string one = type.substr(from, end - from);
            from = end + 1;
            if (!fits(one, v)) {
                expected += (expected.empty() ? "" : sayText("，或者")) + nameOf(one);
                continue;
            }
            if (one.ends_with("[]")) {
                Json list = Json::array();
                for (std::size_t i = 0; i < v.size(); ++i)
                    if (auto item = check(one.substr(0, one.size() - 2), v[i], say("{} 第 {} 项", where, i + 1)))
                        list.push_back(std::move(*item));
                return list;
            }
            if (one.ends_with("{}")) {
                Json all = Json::object();
                for (const auto& [name, item] : v.items())
                    if (auto value = check(one.substr(0, one.size() - 2), item, where + sayText("：") + name)) all[name] = std::move(*value);
                return all;
            }
            return tables().contains(one) ? object(one, v, where + sayText("：")) : v;
        }
        problems_.push_back(say("{} 应为{}", where, expected));
        return {};
    }

    std::vector<std::string>& problems_;
};

}  // namespace

Json knownFields(ConfigFile file, const Json& given, std::vector<std::string>& problems) {
    static const std::map<ConfigFile, std::string> kFiles = {{ConfigFile::Mod, "mod"},
                                                             {ConfigFile::Layout, "layout"},
                                                             {ConfigFile::Theme, "theme"},
                                                             {ConfigFile::Settings, "settings"},
                                                             {ConfigFile::Trigger, "trigger"},
                                                             {ConfigFile::Function, "function"},
                                                             {ConfigFile::Style, "style"}};
    return Checker(problems).object(kFiles.at(file), given, "");
}

}  // namespace cerdr
