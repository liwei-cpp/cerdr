// 重启后恢复：什么时候把工作区写入文件，启动时读取，并检查目录和对话记录还在不在。
// 规则见 docs/mod-design.md 第 5 节“重启后恢复”。
#pragma once
#include <uv.h>

#include <functional>
#include <optional>
#include <string>

#include "server/json.h"
#include "server/uv_handle.h"
#include "server/workspaces.h"

namespace cerdr {

class Restore {
public:
    Restore(uv_loop_t* loop, Workspaces& workspaces, std::string stateFile);
    // 恢复上次的工作区，然后调用 done。没有可以恢复的时立即调用
    void start(std::function<void()> done);
    // 用户要求停止：记下现在的样子
    void stopping();
    // 收到系统的停止信号。各个程序可能已经先结束了，因此不保存现在的样子
    void interrupted();

private:
    std::optional<Json> read();
    void begin();
    void tick();
    void write(const Json& state);

    uv_loop_t* loop_;
    Workspaces& workspaces_;
    const std::string file_;
    Json saved_;                         // 启动时读到的，写入过新的以后为空
    std::optional<Json> seen_, written_;  // 上一次看到的样子；文件中的
    bool stopping_ = false;
    Handle<uv_timer_t> timer_;
};

}  // namespace cerdr
