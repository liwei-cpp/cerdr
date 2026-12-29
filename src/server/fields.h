// 功能定义中的输入和输出，以及 mod 的选项：检查定义本身，以及按定义检查内容。格式见 docs/mod-design.md 第 3 节。
#pragma once
#include <string>

#include "server/json.h"

namespace cerdr {

// 定义有错误时返回说明，没有时为空
std::string fieldsProblem(const Json& fields);
// 检查 given 是否符合定义，并补上默认值。不符合时抛出 std::invalid_argument
Json checkedFields(const Json& fields, const Json& given);

}  // namespace cerdr
