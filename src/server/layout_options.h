// layout 的参数：使用者选好以后，layout 按它们决定自己的内容。只有规则，不读写文件。
// 选好以后是一份普通的 layout，其它模块不知道有参数。见 docs/mod-design.md 第 5 节“layout 的参数”。
#pragma once
#include <string>
#include <vector>

#include "server/json.h"

namespace cerdr {

// layout 文件中的 options 有错误时返回说明
std::string layoutOptionsProblem(const Json& options);
// 每个参数现在的值：written 是用户选过的，没有选过的用 default。不能用的写进 problems；作者已经去掉的不算错误
Json optionValues(const Json& options, const Json& written, std::vector<std::string>& problems);
// 用户给参数选的值。可能是文字，例如来自快捷键；为空时是 now 的下一个。不能用时抛出 std::exception
Json optionValue(const std::string& name, const Json& definition, const Json& given, const Json& now);

// 按 values 选好以后的内容，不含 options。写法有错误时抛出 FormatError
Json chosenLayout(const Json& layout, const Json& values);
// 用来选择内容的参数的全部组合，每一种都含有全部参数，第一种就是 values。太多时抛出 FormatError
std::vector<Json> optionCases(const Json& layout, const Json& values);
// values 与 usual 不同的地方，例如“time 为 白天”，供用户查看
std::string caseName(const Json& values, const Json& usual);

}  // namespace cerdr
