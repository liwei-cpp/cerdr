// 接口的版本：mod 和 layout 能写的字段、模块 Cerdr 和自带的功能，见 docs/mod-design.md“接口的版本”。
// 只增加内容时小号加一；去掉或者改变已有的，大号加一，小号从 0 开始。tests/interface_check.py 检查有没有忘记。
#pragma once
#include <string>

#include "server/json.h"

namespace cerdr {

struct InterfaceVersion {
    int major, minor;
};
constexpr InterfaceVersion kInterface{1, 0};

// 一个 mod.json 或 layout 中写的 cerdr 能不能用。返回不能用的原因，能用时为空。没有写时当作 1.0
std::string interfaceProblem(const Json& given);
std::string interfaceName();  // 现在的版本，例如 1.0

}  // namespace cerdr
