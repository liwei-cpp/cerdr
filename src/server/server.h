// 后台主控程序：创建各个模块，接受连接，直到收到停止请求。
// 具体的能力都在模块中，见 docs/architecture.md 第 1 节。
#pragma once
#include <uv.h>

#include <string>
#include <vector>

#include "server/agent_guide.h"
#include "server/claude_hook.h"
#include "server/calls.h"
#include "server/catalog.h"
#include "server/commands.h"
#include "server/crashes.h"
#include "server/documents.h"
#include "server/files.h"
#include "server/hub.h"
#include "server/installs.h"
#include "server/languages.h"
#include "server/styles.h"
#include "server/machines.h"
#include "server/restore.h"
#include "server/sounds.h"
#include "server/terminals.h"
#include "server/workspaces.h"
#include "server/worktrees.h"

namespace cerdr {

class Server {
public:
    Server(std::string dir, std::vector<MachineSpec> machines);
    ~Server();
    // 运行直到收到停止请求。目录已被另一个 server 使用时返回 false
    bool run();

private:
    std::string dir_;
    uv_loop_t loop_{};
    int lockFd_ = -1;
    uv_pipe_t listener_{};
    uv_signal_t childSignal_{}, termSignal_{}, intSignal_{};
    Hub hub_;
    Files files_;
    Machines machines_;
    Terminals terminals_;
    Catalog catalog_;
    Workspaces workspaces_;
    Calls calls_;
    Commands commands_;
    Languages languages_;
    Documents documents_;
    Worktrees worktrees_;
    Installs installs_;
    Styles styles_;
    AgentGuide guide_;
    ClaudeHook hook_;
    Crashes crashes_;
    Sounds sounds_;
    Restore restore_;
};

}  // namespace cerdr
