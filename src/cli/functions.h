// 使用功能的命令：functions、call、wait、cancel、skill、confirm、styles。主要供 agent 使用，因此输出要能直接读懂。
#pragma once
#include <functional>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace cerdr {

using Json = nlohmann::json;
using SendRequest = std::function<Json(const std::string& method, Json params)>;

// 返回退出代码：完成为 0，失败为 1，用法不对为 2，用户取消为 3
int functionCommand(const std::string& command, const std::vector<std::string>& args, const SendRequest& request);

}  // namespace cerdr
