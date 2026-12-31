#include "server/layout_options.h"

#include <algorithm>
#include <optional>
#include <regex>
#include <set>
#include <stdexcept>

#include "common/say.h"
#include "server/config_reader.h"
#include "server/fields.h"
#include "server/style_files.h"

namespace cerdr {
namespace {

constexpr std::size_t kMaxCases = 256;  // 每次读取都要检查全部组合

// 字体也是文字，其余的种类与功能和 mod 的选项相同
Json plain(Json definition) {
    if (text(definition, "type") == "font") definition["type"] = "string";
    return definition;
}

// 能用来选择内容：开关和几选一
bool selects(const Json& definition) {
    const std::string type = text(definition, "type");
    return type == "bool" || (type == "string" && definition.contains("values"));
}

// 它的全部的值，写成 layout 中的名称
std::vector<std::string> namesOf(const Json& definition) {
    if (text(definition, "type") == "bool") return {"true", "false"};
    return definition["values"].get<std::vector<std::string>>();
}

std::string nameOf(const Json& value) { return value.is_string() ? value.get<std::string>() : value.dump(); }
Json valueOf(const Json& definition, const std::string& name) { return text(definition, "type") == "bool" ? Json(name == "true") : Json(name); }

std::string joined(const std::vector<std::string>& names) {
    std::string all;
    for (const auto& n : names) all += (all.empty() ? "" : sayText("、")) + n;
    return all;
}

const std::regex kName("[A-Za-z_][A-Za-z0-9_]*");

// 没有参数的 layout 里，"$SHELL" 就是普通的文字
bool isReference(const std::string& s, const Json& options) {
    return !options.empty() && s.starts_with('$') && std::regex_match(s.begin() + 1, s.end(), kName);
}

const Json& definitionOf(const Json& options, const std::string& written) {
    const auto it = options.find(written.substr(1));
    if (it == options.end()) throw FormatError(say("用到了 {}，但是 options 中没有这个参数", written));
    return *it;
}

// { "$名称": { 值: 内容, … } }。不是这种写法时返回空
std::optional<std::string> selector(const Json& j) {
    if (!j.is_object()) return {};
    for (const auto& [name, _] : j.items()) {
        if (!name.starts_with('$')) continue;
        if (j.size() != 1) throw FormatError(say("{} 应单独写成一个对象，不能与别的内容写在一起", name));
        return name;
    }
    return {};
}

const Json& branches(const Json& options, const std::string& written, const Json& given) {
    const Json& definition = definitionOf(options, written);
    if (!selects(definition)) throw FormatError(say("{} 不是开关，也不是几选一，不能用来选择内容", written));
    if (!given.is_object()) throw FormatError(say("{} 应为一个对象，左边是参数的值，右边是内容", written));
    const auto names = namesOf(definition);
    for (const auto& [name, content] : given.items())
        if (!std::ranges::contains(names, name)) throw FormatError(say("{} 的值不能是 {}，可以用 {}", written, name, joined(names)));
    return given;
}

// 没有内容时为空，这一项就没有了
std::optional<Json> choose(const Json& j, const Json& options, const Json& values) {
    if (j.is_string()) {
        const auto s = j.get<std::string>();
        if (!isReference(s, options)) return j;
        definitionOf(options, s);
        return values.at(s.substr(1));
    }
    if (const auto name = selector(j)) {
        const Json& all = branches(options, *name, j[*name]);
        const auto it = all.find(nameOf(values.at(name->substr(1))));
        return it != all.end() ? choose(*it, options, values) : std::nullopt;
    }
    if (!j.is_structured()) return j;
    Json out = j.is_array() ? Json::array() : Json::object();
    for (const auto& [name, v] : j.items())
        if (auto chosen = choose(v, options, values)) {
            if (j.is_array()) out.push_back(std::move(*chosen));
            else out[name] = std::move(*chosen);
        }
    return out;
}

// 其中用来选择内容的参数，包括现在没有选的那些内容里的
void selectors(const Json& j, const Json& options, std::set<std::string>& found) {
    if (const auto name = selector(j)) {
        branches(options, *name, j[*name]);
        found.insert(name->substr(1));
    }
    if (j.is_string() && isReference(j.get<std::string>(), options)) definitionOf(options, j.get<std::string>());
    if (j.is_structured())
        for (const Json& v : j) selectors(v, options, found);
}

Json without(Json layout) {
    layout.erase("options");
    return layout;
}

}  // namespace

std::string layoutOptionsProblem(const Json& options) {
    if (!options.is_object()) return say("应为一个对象");
    static const std::set<std::string> kTypes = {"bool", "string", "int", "number", "color", "font"};
    Json all = Json::object();
    for (const auto& [name, o] : options.items()) {
        if (!o.is_object()) return say("{} 应为一个对象", name);
        if (!std::regex_match(name, kName)) return say("{} 不能用作名称，只能用字母、数字和下划线", name);
        const std::string type = text(o, "type");
        if (type.empty()) return say("{} 缺少 type", name);
        if (!kTypes.contains(type)) return say("{} 的 type 不能是 {}", name, type);
        if (text(o, "description").empty()) return say("{} 缺少 description，它是界面上显示的名称", name);
        if (type == "string" && (!o.contains("values") || o["values"].empty())) return say("{} 应写明 values，即可以选的几种", name);
        if (type == "int" || type == "number") {
            if (!o.contains("min") || !o.contains("max")) return say("{} 应写明 min 和 max", name);
            if (!(o["min"] < o["max"])) return say("{} 的 min 应小于 max", name);
        }
        all[name] = plain(o);
        if (type != "string") all[name].erase("values");
    }
    return optionsProblem(all);
}

Json optionValues(const Json& options, const Json& written, std::vector<std::string>& problems) {
    Json values = Json::object();
    for (const auto& [name, o] : options.items()) {
        values[name] = o["default"];
        if (!written.contains(name)) continue;
        try {
            values[name] = checkedFields({{name, plain(o)}}, {{name, written[name]}}).at(name);
        } catch (const std::invalid_argument& e) {
            problems.push_back(e.what());
        }
    }
    return values;
}

Json optionValue(const std::string& name, const Json& definition, const Json& given, const Json& now) {
    const std::string type = text(definition, "type");
    if (given.is_null()) {
        if (!selects(definition)) throw FormatError(say("{} 不是开关，也不是几选一，要写明改成多少", name));
        const auto names = namesOf(definition);
        const auto at = std::ranges::find(names, nameOf(now));
        return valueOf(definition, at == names.end() || at + 1 == names.end() ? names.front() : *(at + 1));
    }
    Json value = given;
    if (given.is_string() && (type == "bool" || type == "int" || type == "number")) {
        const Json read = Json::parse(given.get<std::string>(), nullptr, false);
        if (read.is_boolean() || read.is_number()) value = read;
    }
    return checkedFields({{name, plain(definition)}}, {{name, value}}).at(name);
}

Json chosenLayout(const Json& layout, const Json& values) {
    if (!layout.is_object()) return layout;  // 由读取它的说明
    return choose(without(layout), layout.value("options", Json::object()), values).value_or(Json::object());
}

std::vector<Json> optionCases(const Json& layout, const Json& values) {
    std::vector<Json> all{values};
    if (!layout.is_object()) return all;
    const Json options = layout.value("options", Json::object());
    std::set<std::string> used;
    selectors(without(layout), options, used);
    for (const std::string& name : used) {
        const std::size_t before = all.size();
        for (const std::string& other : namesOf(options[name])) {
            if (other == nameOf(values[name])) continue;
            for (std::size_t i = 0; i < before; ++i) {
                Json one = all[i];
                one[name] = valueOf(options[name], other);
                all.push_back(std::move(one));
            }
        }
        if (all.size() > kMaxCases) throw FormatError(say("参数的组合太多，最多 {} 种", kMaxCases));
    }
    return all;
}

std::string caseName(const Json& values, const Json& usual) {
    std::vector<std::string> parts;
    for (const auto& [name, v] : values.items())
        if (v != usual[name]) parts.push_back(say("{} 为 {}", name, nameOf(v)));
    return joined(parts);
}

}  // namespace cerdr
