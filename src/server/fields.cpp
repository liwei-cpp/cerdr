#include "server/fields.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

#include "server/themes.h"

namespace cerdr {
namespace {

const std::set<std::string> kTypes = {"string", "int", "number", "bool", "color", "path", "object"};

Json checkedValue(const Json& definition, const std::string& type, const Json& v, const std::string& name) {
    const auto wrong = [&](const char* expected) { return std::invalid_argument(name + " 应为" + expected); };
    if (type.ends_with("[]")) {
        if (!v.is_array()) throw wrong("数组");
        Json list = Json::array();
        for (std::size_t i = 0; i < v.size(); ++i)
            list.push_back(checkedValue(definition, type.substr(0, type.size() - 2), v[i],
                                        name + "[" + std::to_string(i) + "]"));
        return list;
    }
    if (type == "object") {
        if (!v.is_object()) throw wrong("对象");
        if (!definition.contains("fields")) return v;
        try {
            return checkedFields(definition["fields"], v);
        } catch (const std::invalid_argument& e) {
            throw std::invalid_argument(name + " 中的 " + e.what());
        }
    }
    if (type == "bool") {
        if (!v.is_boolean()) throw wrong("真或假");
        return v;
    }
    if (type == "int" || type == "number") {
        // JavaScript 中的整数可能写成 3.0
        const double n = v.is_number() ? v.get<double>() : NAN;
        if (type == "int" && std::trunc(n) != n) throw wrong("整数");
        if (std::isnan(n)) throw wrong("数字");
        if (definition.contains("min") && n < definition["min"].get<double>())
            throw std::invalid_argument(name + " 不能小于 " + definition["min"].dump());
        if (definition.contains("max") && n > definition["max"].get<double>())
            throw std::invalid_argument(name + " 不能大于 " + definition["max"].dump());
        return type == "int" ? Json(static_cast<long long>(n)) : v;
    }
    if (!v.is_string()) throw wrong("文字");
    if (type == "color" && !isColor(v.get<std::string>())) throw wrong("颜色，例如 #1e1e1e");
    if (definition.contains("values") && std::ranges::count(definition["values"], v) == 0) {
        std::string all;
        for (const Json& one : definition["values"]) all += (all.empty() ? "" : "、") + one.get<std::string>();
        throw std::invalid_argument(name + " 不能是 " + v.get<std::string>() + "，可以用 " + all);
    }
    // 调用者的当前目录与这里不同，相对路径没有意义
    if (type == "path" && !v.get<std::string>().starts_with('/')) throw wrong("绝对路径");
    return v;
}

}  // namespace

std::string fieldsProblem(const Json& fields) {
    if (!fields.is_object()) return "应为一个对象";
    for (const auto& [name, f] : fields.items()) {
        if (!f.is_object()) return name + " 应为一个对象";
        std::string type = text(f, "type");
        while (type.ends_with("[]")) type.resize(type.size() - 2);
        if (!kTypes.contains(type)) return name + " 的 type 不能是 " + (type.empty() ? "空" : type);
        for (const char* limit : {"min", "max"})
            if (f.contains(limit) && !f[limit].is_number()) return name + " 的 " + limit + " 应为数字";
        if (const auto v = f.find("values"); v != f.end() && (!v->is_array() || !std::ranges::all_of(*v, [](const Json& one) { return one.is_string(); })))
            return name + " 的 values 应为文字的数组";
        if (f.contains("fields"))
            if (const std::string inner = fieldsProblem(f["fields"]); !inner.empty()) return name + " 中的 " + inner;
    }
    return {};
}

Json checkedFields(const Json& fields, const Json& given) {
    for (const auto& [name, v] : given.items())
        if (!fields.contains(name)) {
            std::string known;
            for (const auto& [k, f] : fields.items()) known += (known.empty() ? "" : "、") + k;
            throw std::invalid_argument("不认识 " + name + (known.empty() ? "，这里不需要任何内容" : "，可以使用：" + known));
        }
    Json out = Json::object();
    for (const auto& [name, f] : fields.items()) {
        if (given.contains(name) && !given[name].is_null())
            out[name] = checkedValue(f, text(f, "type"), given[name], name);
        else if (f.contains("default"))
            out[name] = f["default"];
        else if (flag(f, "required"))
            throw std::invalid_argument("缺少 " + name);
    }
    return out;
}

}  // namespace cerdr
