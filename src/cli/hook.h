// 由 Claude Code 在准备修改文件时运行（PreToolUse hook，写在 integrations/claude-code 中）。这时它还没有询问用户，
// 有了回答就不再询问，因此终端里不会再显示一遍对比。
//
// 只有 cerdr 的终端里的 Claude Code 会运行它，但环境变量会被继承，例如在其中启动的 tmux 和编辑器。
// 因此只在确实位于 cerdr 的终端里、用户已经开启，并且一切正常时才显示对比。
// 其余情况都不输出任何内容并正常结束，由 Claude Code 照常自己询问，与没有安装 cerdr 时相同。
#pragma once
#include <functional>

#include "cli/functions.h"

namespace cerdr {

// connect 连接后台程序，没有运行时抛出异常
void hookCommand(const std::function<SendRequest()>& connect);

}  // namespace cerdr
