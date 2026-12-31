#include "server/interface_version.h"

#include <format>
#include <regex>

#include "common/say.h"

namespace cerdr {

std::string interfaceName() { return std::format("{}.{}", kInterface.major, kInterface.minor); }

std::string interfaceProblem(const Json& given) {
    if (!given.is_object()) return "";  // 由调用者说明
    static const std::regex kForm("([1-9][0-9]{0,3})\\.(0|[1-9][0-9]{0,3})");
    const Json one = given.value("cerdr", Json("1.0"));
    const std::string written = one.is_string() ? one.get<std::string>() : "";
    std::smatch part;
    if (!std::regex_match(written, part, kForm)) return say("cerdr 应写明接口的版本，例如 \"{}\"", interfaceName());
    const int major = std::stoi(part[1]), minor = std::stoi(part[2]);
    if (major < kInterface.major) return say("它按接口 {} 编写，不能用于这里的 cerdr（接口 {}），请更新它", written, interfaceName());
    if (major > kInterface.major || minor > kInterface.minor) return say("它需要接口 {}，这里的 cerdr 只有 {}，请更新 cerdr", written, interfaceName());
    return "";
}

}  // namespace cerdr
