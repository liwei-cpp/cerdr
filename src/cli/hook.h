// 由 Claude Code 运行（hook 写在 integrations 中）：
// - 会话开始、恢复或换了编号时（SessionStart）：告诉 cerdr 这个终端里是哪个会话，重启后用来继续。
// - 工具运行完、一轮结束时（PostToolBatch、Stop，不等它们结束）：告诉 cerdr 使用的模型，以及上下文用了多少。
// - 准备修改文件时（PreToolUse）：这时它还没有询问用户，有了回答就不再询问，因此终端里不会再显示一遍对比。
//
// 只有 cerdr 的终端里的 Claude Code 会运行它，但环境变量会被继承，例如在其中启动的 tmux 和编辑器。
// 因此只在确实位于 cerdr 的终端里，并且一切正常时才起作用，显示对比还要用户已经开启。
// 其余情况都不输出任何内容并正常结束，由 Claude Code 照常自己处理，与没有安装 cerdr 时相同。
#pragma once
#include <functional>

#include "cli/functions.h"

namespace cerdr {

// connect 连接后台程序，没有运行时抛出异常
void hookCommand(const std::function<SendRequest()>& connect);

}  // namespace cerdr
