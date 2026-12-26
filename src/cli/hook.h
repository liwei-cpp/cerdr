// 由 Claude Code 在准备询问用户“是否允许修改文件”时运行（PermissionRequest hook，由 server 的 claude_hook 登记）。
//
// 这条命令对用户所有的 Claude Code 都有效，因此只在确实位于 cerdr 的终端里、并且一切正常时才显示对比。
// 其余情况都不输出任何内容并正常结束，由 Claude Code 照常自己询问，与没有安装 cerdr 时相同。
#pragma once
#include <functional>

#include "cli/functions.h"

namespace cerdr {

// connect 连接后台程序，没有运行时抛出异常
void hookCommand(const std::function<SendRequest()>& connect);

}  // namespace cerdr
