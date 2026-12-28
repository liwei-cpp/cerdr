// 功能调用：从发起到返回结果的过程，规则见 docs/mod-design.md 第 8 节。
//
// 每次调用恰好有一个结果：完成、取消或失败。等待结果的命令可以中断，之后再继续等。
//
// 请用户确认的调用（功能定义中有 "confirm": true）代替 agent 在终端里的询问，因此发起的命令断开，
// 或者终端里的 agent 已经结束时，调用取消。面板留到 agent 停下来，这样接连确认几次时不会反复打开和关闭。
#pragma once
#include <uv.h>

#include <functional>
#include <list>
#include <map>
#include <string>
#include <vector>

#include "server/catalog.h"
#include "server/hub.h"
#include "server/uv_handle.h"
#include "server/workspaces.h"

namespace cerdr {

class Calls {
public:
    // dir 是运行目录，自动打开的窗口用它找到这个 server
    Calls(uv_loop_t* loop, Hub& hub, const Catalog& catalog, Workspaces& workspaces, std::string dir);
    // 用户在这个工作区中做完了请他做的事，或者关掉了它。agent 自己取消的不算
    std::function<void(const std::string& workspace)> answered;

private:
    struct Call {
        std::string id, function, mod, term, workspace, folder;
        Json input;
        std::string panel;   // 正在显示的面板，还没有打开时为空
        bool answers = false;  // 功能有返回结果，要等用户完成；否则打开面板就算完成
        bool queued = false;   // 同一工作区中有另一个调用在使用这个 mod
        bool given = false;    // 调用者指定了 mod
        bool confirms = false;  // 请用户确认
        std::uint64_t client = 0;  // 确认：发起它的连接
        Json result;           // 结束后的状态和输出，没有结束时为 null
        std::vector<Request> waiters;
    };

    void start(const Request& r);
    void open(Call& c);
    void finish(Call& c, const std::string& status, Json output, const std::string& message = {},
                bool next = true);
    void openNext(const std::string& workspace, const std::string& mod, bool confirms);
    void closeKept();
    bool busy(const std::string& term) const;
    void showWindow(const std::string& workspace);
    Call& find(const Json& params);
    Call* byId(const std::string& id);
    Call& ofPanel(const Json& params);

    uv_loop_t* loop_;
    Hub& hub_;
    const Catalog& catalog_;
    Workspaces& workspaces_;
    const std::string dir_;
    std::uint64_t next_ = 1, windowAsked_ = 0;
    std::list<Call> calls_;  // 按发起的顺序，包括最近结束的

    struct Agent {
        std::string state;  // 终端里的程序报告的状态，例如 working，没有时为空
        std::uint64_t since = 0;
    };
    std::map<std::string, Agent> agents_;      // 按终端
    std::map<std::string, std::string> kept_;  // 已经确认过、留给下一次的面板 → 终端
    Handle<uv_timer_t> watching_;              // 有留着的面板时运行
};

}  // namespace cerdr
