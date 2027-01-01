#include "server/style_files.h"

#include <algorithm>
#include <stdexcept>
#include <vector>

#include "common/paths.h"
#include "common/say.h"
#include "server/fields.h"
#include "server/themes.h"

namespace fs = std::filesystem;

namespace cerdr {
namespace {

constexpr const char* kStates[] = {"hover", "selected"};

bool isState(const std::string& name) { return std::ranges::find(kStates, name) != std::end(kStates); }

// 鼠标经过和选中时能改变的：不包括尺寸，否则界面会跳动
const Json& stateFields() {
    static const Json kFields = [] {
        Json some = Json::object();
        for (const auto& [name, field] : partFields().items())
            if (flag(field, "state")) some[name] = field;
        return some;
    }();
    return kFields;
}

// theme 中颜色的名称，例如 accent
bool isThemeColor(const Json& theme, const Json& name) {
    if (!name.is_string()) return false;
    const auto it = theme.find(name.get<std::string>());
    return it != theme.end() && it->is_string() && isColor(it->get<std::string>());
}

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
        if (!fs::is_regular_file(p, ec)) throw FormatError(say("找不到文件 {}", path.get<std::string>()));
        return p.string();
    };
    // 类型是 path 或者 path[] 时，换成绝对路径
    const auto isFile = [](const std::string& type) { return type == "path" || type == "path[]"; };
    const auto placed = [&](const std::string& type, Json value) {
        if (type == "path" && value.is_string()) return Json(place(value));
        if (type == "path[]" && value.is_array())
            for (Json& one : value)
                if (one.is_string()) one = place(one);
        return value;
    };
    const Mod* m = out.styled(id);
    if (!m) {  // 先留着，装上以后生效
        std::vector<std::string> ids;
        for (const Mod& one : out.mods) ids.push_back(one.id);
        if (const std::string near = nearName(id, ids); !near.empty() && !std::ranges::count(out.installed, id))
            read.problem(file, say("styles：没有安装 {}，是不是 {}", id, near));
        if (kept) (*kept)[id].update(given);
        return;
    }
    ModStyle& s = out.styles[id];
    if (!given.empty()) s.from = !byUser ? "layout" : kept ? "user" : "settings";
    const auto attempt = [&](const std::string& name, const auto& change) {
        try {
            change();
        } catch (const std::exception& e) {
            read.problem(file, where + name + sayText("：") + e.what());
        }
    };
    if (given.contains("icon"))
        attempt("icon", [&] {
            if (id == CatalogData::kControls) throw FormatError(say("{}没有图标", m->title));
            s.icon = place(given["icon"]);
            s.iconRevision = revision;
            s.ownIcon = byUser;
            if (kept) (*kept)[id]["icon"] = s.icon;
        });
    const Json options = given.value("options", Json::object()), parts = given.value("parts", Json::object());
    for (const auto& [name, v] : options.items())
        attempt("options", [&, &name = name, &v = v] {
            if (m->options.empty()) throw FormatError(say("“{}”没有可以调整的选项", m->title));
            const std::string type = m->options.contains(name) ? text(m->options[name], "type") : "";
            const Json value = checkedFields(m->options, {{name, placed(type, v)}}).at(name);
            s.options[name]["value"] = value;
            if (isFile(type)) s.options[name]["revision"] = revision;
            if (kept) (*kept)[id]["options"][name] = value;
        });
    for (const auto& [name, v] : parts.items())
        attempt("parts", [&, &name = name, &v = v] {
            if (!m->parts.contains(name) && !out.controls.parts.contains(name)) {
                Json known = m->parts;
                known.update(out.controls.parts);
                std::string all;
                for (const auto& [one, _] : known.items()) all += (all.empty() ? "" : sayText("、")) + one;
                throw FormatError(say("不认识 {}，可以使用：{}", name, all));
            }
            if (!v.is_object()) throw FormatError(say("{} 应为一个对象", name));
            const auto look = [&](const Json& written, Json& now, Json* keep, const std::string& state) {
                for (const auto& [field, value] : written.items())
                    attempt("parts" + sayText("：") + name + (state.empty() ? "" : sayText("：") + state), [&, &field = field, &value = value] {
                        if (state.empty() && isState(field)) return;
                        const Json known = state.empty() ? partFields() : stateFields();
                        const std::string type = known.contains(field) ? text(known[field], "type") : "";
                        const bool named = type == "color" && isThemeColor(out.theme, value);
                        const Json used = checkedFields(known, {{field, named ? out.theme[value.get<std::string>()] : placed(type, value)}}).at(field);
                        now[field] = used;
                        if (isFile(type)) now[field + "Revision"] = revision;
                        if (keep) (*keep)[field] = named ? value : used;  // 换了主题以后仍跟着变
                    });
            };
            Json* keep = kept ? &(*kept)[id]["parts"][name] : nullptr;
            look(v, s.parts[name], keep, "");
            for (const char* state : kStates)
                if (const auto it = v.find(state); it != v.end()) {
                    if (!it->is_object()) throw FormatError(say("{}：{} 应为一个对象", name, state));
                    look(*it, s.parts[name][state], keep ? &(*keep)[state] : nullptr, state);
                }
        });
}

// 与公用控件相像的部件，没有写的照它的样子。parts 是声明的部件
void likeControls(Json& all, const Json& parts) {
    for (const auto& [name, part] : parts.items()) {
        const auto like = all.find(text(part, "like"));
        if (like == all.end()) continue;
        Json now = *like;
        for (const Json& field : part.value("except", Json::array())) now.erase(field.get<std::string>());
        if (const auto it = all.find(name); it != all.end()) now.update(*it, true);
        all[name] = std::move(now);
    }
}

// 依次读取各处写的样式
void readWritten(ConfigReader& read, const fs::path& own, const fs::path& settings) {
    CatalogData& out = read.out();
    const auto each = [&](const fs::path& file, const Json& from, const std::string& revision, bool byUser, Json* kept) {
        for (const auto& [id, style] : from.items()) apply(read, file, "styles" + sayText("：") + id + sayText("："), id, style, revision, byUser, kept);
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

}  // namespace

std::string optionsProblem(const Json& options) {
    if (const std::string wrong = fieldsProblem(options); !wrong.empty()) return wrong;
    for (const auto& [name, option] : options.items()) {
        if (!option.contains("default")) return say("{} 缺少 default", name);
        const std::string type = text(option, "type");
        if (type == "path" && option["default"] == "") continue;  // 默认没有
        try {
            checkedFields(options, {{name, option["default"]}});
        } catch (const std::invalid_argument& e) {
            return "default" + sayText("：") + e.what();
        }
    }
    return {};
}

std::string partsProblem(const Json& parts, const Json& controls) {
    for (const auto& [name, part] : parts.items()) {
        if (!part.is_object()) return say("{} 应为一个对象", name);
        if (controls.contains(name)) return say("{} 是公用控件的名称，换一个", name);
        for (const auto& [field, v] : part.items()) {
            const bool right = field == "except" ? v.is_array() && std::ranges::all_of(v, [](const Json& one) { return one.is_string(); }) : v.is_string();
            if (field != "description" && field != "like" && field != "except") return say("{}：不认识 {}，可以写的有 description、like、except", name, field);
            if (!right) return field == "except" ? say("{} 的 except 应为文字的数组", name) : say("{} 的 {} 应为文字", name, field);
        }
        if (const std::string like = text(part, "like"); !like.empty() && !controls.contains(like)) return say("{} 的 like 应为公用控件的名称，没有 {}", name, like);
    }
    return {};
}

const Json& partFields() {
    static const Json kFields = Json::parse(R"({
        "fill":         {"type": "color", "state": true, "description": "底色，可以是透明的"},
        "fillTo":       {"type": "color", "state": true, "description": "底色渐变到的颜色，从上到下"},
        "across":       {"type": "bool", "description": "渐变从左到右"},
        "border":       {"type": "color", "state": true, "description": "边框的颜色"},
        "borderWidth":  {"type": "int", "min": 0, "max": 8, "state": true, "description": "边框的粗细，像素"},
        "sides":        {"type": "string[]", "values": ["top", "bottom", "left", "right"], "description": "只画这几边的边框，这时没有圆角"},
        "radius":       {"type": "int", "min": 0, "max": 60, "description": "圆角，像素"},
        "image":        {"type": "path", "state": true, "description": "画在底色上面的图片，拉伸到占满，常用作花纹边框"},
        "edges":        {"type": "int", "min": 0, "max": 100, "description": "图片四边不拉伸的宽度，像素"},
        "tile":         {"type": "bool", "description": "图片的中间部分重复，而不是拉伸"},
        "shadow":       {"type": "color", "description": "阴影的颜色，通常是半透明的"},
        "shadowSize":   {"type": "int", "min": 0, "max": 40, "description": "阴影向外变淡的距离，为 0 时边缘清楚"},
        "shadowOffset": {"type": "int", "min": 0, "max": 20, "description": "阴影向右下移动的距离"},
        "height":       {"type": "int", "min": 16, "max": 120, "description": "高度，像素。内容的高度会变化的部件不使用"},
        "padding":      {"type": "int", "min": 0, "max": 60, "description": "左右的空白，像素"},
        "spacing":      {"type": "int", "min": 0, "max": 40, "description": "与下一项的距离，像素，用于列表中的一项"},
        "text":         {"type": "color", "state": true, "description": "主要文字的颜色"},
        "detail":       {"type": "color", "state": true, "description": "次要文字的颜色"},
        "font":         {"type": "string", "description": "字体的名称"},
        "fontSize":     {"type": "int", "min": 8, "max": 40, "description": "主要文字的大小，像素。其它文字跟着变大或变小"},
        "weight":       {"type": "int", "min": 100, "max": 600, "description": "文字的粗细，400 是一般的，600 是加粗"},
        "letterSpacing": {"type": "number", "min": -2, "max": 10, "description": "字间距，像素"}
    })");
    return kFields;
}

void readStyles(ConfigReader& read, const fs::path& own, const fs::path& settings) {
    CatalogData& out = read.out();
    const auto begin = [&](const Mod& m) {
        ModStyle& s = out.styles[m.id];
        if (!m.icon.empty()) s.icon = (fs::path(m.dir) / m.icon).string();
        s.iconRevision = m.revision;
        s.options = m.options;
        for (Json& option : s.options) option["value"] = option["default"];
    };
    begin(out.controls);
    for (const Mod& m : out.mods) begin(m);
    readWritten(read, own, settings);
    // 先看 mod 的，再看公用控件的
    ModStyle& controls = out.styles[CatalogData::kControls];
    for (const Mod& m : out.mods) {
        ModStyle& s = out.styles[m.id];
        s.looks = controls.parts;
        s.looks.update(s.parts, true);
        likeControls(s.looks, out.controls.parts);
        likeControls(s.looks, m.parts);
    }
    controls.looks = controls.parts;
    likeControls(controls.looks, out.controls.parts);
}

}  // namespace cerdr
