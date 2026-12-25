// JSON 消息中字段的读取。字段缺失或类型不符时使用默认值；不认识的字段自然被忽略。
#pragma once
#include <nlohmann/json.hpp>
#include <string>

namespace cerdr {

using Json = nlohmann::json;

inline int num(const Json& m, const char* k, int d) {
    const auto it = m.find(k);
    return it != m.end() && it->is_number() ? static_cast<int>(it->get<double>()) : d;
}
inline double real(const Json& m, const char* k, double d) {
    const auto it = m.find(k);
    return it != m.end() && it->is_number() ? it->get<double>() : d;
}
inline std::string text(const Json& m, const char* k, std::string d = {}) {
    const auto it = m.find(k);
    return it != m.end() && it->is_string() ? it->get<std::string>() : d;
}
inline bool flag(const Json& m, const char* k) {
    const auto it = m.find(k);
    return it != m.end() && it->is_boolean() && it->get<bool>();
}

}  // namespace cerdr
