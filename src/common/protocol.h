// 协议常量。消息格式见 docs/protocol.md。
#pragma once
#include <cstddef>
#include <cstdint>

namespace cerdr::protocol {

inline constexpr int kVersion = 1;
// 单条消息的上限，防止异常数据占满内存
inline constexpr std::size_t kMaxMessage = 32u << 20;

// 文字属性，画面消息中每段文字的最后一项
enum Attr : std::uint32_t {
    Bold = 1 << 0,
    Italic = 1 << 1,
    Faint = 1 << 2,
    Inverse = 1 << 3,
    Invisible = 1 << 4,
    Strike = 1 << 5,
    Overline = 1 << 6,
    Blink = 1 << 7,
    // 整段是一个字形，由多个码点组成，不能拆开
    Cluster = 1 << 8,
    // 下划线样式占 3 位：0 无，1 单线，2 双线，3 波浪，4 点，5 短横
    UnderlineShift = 9,
};

}  // namespace cerdr::protocol
