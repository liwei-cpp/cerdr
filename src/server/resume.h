// 终端里的程序说明的恢复方法：重启后用什么命令继续。只有规则，不认识具体的 agent。
// 格式见 docs/protocol.md 的 term.resume。
#pragma once
#include <string>

#include "server/json.h"

namespace cerdr {

// 检查并取出 {argv, file, fresh}。这条命令以后会代替用户在 shell 里输入，格式不合适时抛出 std::runtime_error
Json resumeFrom(const Json& given);
// 写成在 shell 里输入的一行
std::string commandLine(const Json& argv);

}  // namespace cerdr
