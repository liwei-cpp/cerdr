// 新建的终端里加载哪些 Claude Code 的插件，以及“写入之前确认”的开关。规则见 docs/workspaces.md“重启后恢复”和 docs/mod-design.md 第 8 节。
//
// 插件随程序提供（integrations），其中的 hook 运行 cerdr hook（src/cli/hook.cpp）：claude-code-session 报告会话编号，
// 总是加载；claude-code 在修改文件之前由 cerdr 代替它询问用户，由用户决定。它们通过环境变量告诉 Claude Code，
// 变量只在 cerdr 的终端里有，因此不改动用户的设置，在别处使用 Claude Code 时完全没有变化。
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "server/background.h"
#include "server/catalog.h"
#include "server/hub.h"

namespace cerdr {

class ClaudeHook {
public:
    // agentDir 是 Claude Code 的设置目录，不存在时表示没有安装
    ClaudeHook(uv_loop_t* loop, Hub& hub, Catalog& catalog, std::string agentDir, std::string stateFile);
    // 新建的终端需要的环境变量
    std::vector<std::pair<std::string, std::string>> environment() const;

private:
    void check(std::function<void()> done);
    void remember(const std::string& answer);
    void announce();
    Json describe() const;

    uv_loop_t* loop_;
    Hub& hub_;
    const Catalog& catalog_;
    const std::string agentDir_, stateFile_;
    std::string answer_;  // 用户的决定：on、off，还没有回答时为空
    bool installed_ = false;
    Json announced_;
    Turns turns_;
};

}  // namespace cerdr
