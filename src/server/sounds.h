// agent 做完了或者需要用户时播放声音。放在后台程序中，窗口关着时也能提醒。
// 什么时候响、用哪个文件，见 docs/mod-design.md 第 5 节“声音”。
#pragma once
#include <uv.h>

#include <map>
#include <string>

#include "server/catalog.h"
#include "server/hub.h"
#include "server/terminals.h"
#include "server/uv_handle.h"

namespace cerdr {

class Sounds {
public:
    Sounds(uv_loop_t* loop, Hub& hub, Catalog& catalog, const Terminals& terminals);
    ~Sounds();
    // 用户刚在这个工作区中做完一件事，就在跟前
    void answered(const std::string& workspace) { workspaces_[workspace].answeredAt = uv_now(loop_); }

private:
    struct Workspace {
        std::map<std::string, std::string> calls;  // 正在请用户做事的面板 → 调用的编号
        std::uint64_t answeredAt = 0;              // 用户上一次做完的时间
    };
    void terminalChanged(const Json& info);
    void workspaceChanged(const Json& info);
    void want(const std::string& state);  // 稍后播放，同时有几个时只播放最要紧的
    void play();
    void start();  // 用 player_ 播放 file_
    void stopped(bool ok);

    uv_loop_t* loop_;
    Hub& hub_;
    Catalog& catalog_;
    const Terminals& terminals_;
    std::map<std::string, std::string> states_;  // 终端 → 状态
    std::map<std::string, Workspace> workspaces_;
    std::string wanted_;  // 等待播放的，没有时为空
    std::string file_;    // 正在播放的，没有时为空
    std::size_t player_ = 0;
    std::uint64_t startedAt_ = 0;
    Handle<uv_timer_t> delay_, limit_;
    Handle<uv_process_t> process_;
};

}  // namespace cerdr
