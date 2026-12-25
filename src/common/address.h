// 终端地址，写作 "local/t3"、"box/t3"。
//
// 总是包含机器名：类型上不提供只有编号的地址，见 docs/architecture.md 第 3 节第 1 条。
// 每个 server 都把自己叫作 "local"；机器名由连接方决定，转发时替换。
#pragma once
#include <compare>
#include <optional>
#include <string>
#include <string_view>

namespace cerdr {

inline constexpr std::string_view kLocalMachine = "local";

class TermAddr {
public:
    TermAddr(std::string machine, std::string id)
        : machine_(std::move(machine)), id_(std::move(id)) {}

    static std::optional<TermAddr> parse(std::string_view s) {
        const auto slash = s.find('/');
        if (slash == std::string_view::npos || slash == 0 || slash + 1 == s.size()) return {};
        if (s.find('/', slash + 1) != std::string_view::npos) return {};
        return TermAddr(std::string(s.substr(0, slash)), std::string(s.substr(slash + 1)));
    }

    const std::string& machine() const { return machine_; }
    const std::string& id() const { return id_; }
    bool isLocal() const { return machine_ == kLocalMachine; }
    std::string str() const { return machine_ + "/" + id_; }
    TermAddr on(std::string_view machine) const { return {std::string(machine), id_}; }
    auto operator<=>(const TermAddr&) const = default;

private:
    std::string machine_, id_;
};

}  // namespace cerdr
