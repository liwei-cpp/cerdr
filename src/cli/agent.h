// cerdr agent：另开一个 Claude Code，把一件事交给它。主要由别的 agent 在用户要求时运行，规则见
// docs/mod-design.md 第 5 节“另开一个 agent”。
#pragma once
#include <string>
#include <vector>

#include "cli/functions.h"

namespace cerdr {

constexpr const char* kAgentUsage = "cerdr agent <名字> <任务> [--worktree <新分支>] [--folder <目录>]";

// 返回退出代码：已经启动为 0，没有启动成功为 1，用法不对为 2
int agentCommand(const std::vector<std::string>& args, const SendRequest& request);

}  // namespace cerdr
