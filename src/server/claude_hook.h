// “写入之前确认”的开关：在 Claude Code 的设置中登记一条 hook，它准备修改文件、将要询问用户时运行
// cerdr hook（src/cli/hook.cpp），由 cerdr 显示对比。规则见 docs/mod-design.md 第 8 节。
//
// 用户同意后才写入，只增加或去掉自己的这一条。设置对所有终端都有效，因此不在 cerdr 的终端里、
// 或者 cerdr 已经不在时，这条命令立即结束，由 Claude Code 照常询问。
#pragma once
#include <string>

#include "server/background.h"
#include "server/catalog.h"
#include "server/hub.h"

namespace cerdr {

class ClaudeHook {
public:
    // agentDir 是 Claude Code 的设置目录，不存在时表示没有安装
    ClaudeHook(uv_loop_t* loop, Hub& hub, Catalog& catalog, std::string agentDir, std::string stateFile);

private:
    void check(std::function<void()> done);
    void set(const Request& r);
    void remember(const std::string& answer);
    void announce();
    Json describe() const;

    uv_loop_t* loop_;
    Hub& hub_;
    const Catalog& catalog_;
    const std::string agentDir_, file_, stateFile_;
    std::string answer_;  // 用户的决定：on、off，还没有回答时为空
    bool installed_ = false, on_ = false;
    Json announced_;
    Turns turns_;
};

}  // namespace cerdr
