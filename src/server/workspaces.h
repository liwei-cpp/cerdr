// 全部工作区：新建、打开和关闭面板、移动、换用别的 mod，以及跟随终端的变化。一个工作区的内容见 workspace。
//
// 只通过 hub 与终端配合，因此工作区里的终端可以在其它机器上。
// 规则见 docs/mod-design.md 第 5 节“工作区”。
#pragma once
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "server/catalog.h"
#include "server/files.h"
#include "server/hub.h"
#include "server/workspace.h"

namespace cerdr {

class Workspaces {
public:
    Workspaces(Hub& hub, Catalog& catalog, Files& files);

    // 以下供 restore 使用。save 是可以恢复的全部内容，restore 的参数与它相同，只是其中的 terminal
    // 换成了启动终端的参数。所有终端都启动以后调用 done
    Json save() const;
    void restore(const Json& saved, std::function<void()> done);

    // 以下供 calls 使用。面板的 call 是等待其结果的调用，打开面板时由参数指定
    std::string of(const std::string& term) const;  // 终端所在的工作区，没有时为空
    std::string current() const;                    // 用户最近查看的，没有工作区时为空
    bool exists(const std::string& workspace) const;
    std::string modOf(const std::string& panel) const;  // 正在显示它的 mod，已经关闭时为空
    bool release(const std::string& panel);  // 不再有人等这个面板的结果。返回可不可以关闭它
    // 有人在等结果的面板被关闭时通知
    void onCallDropped(std::function<void(const std::string& call)> f) { callDropped_ = std::move(f); }
    // 有人在等结果的面板换成由另一个 mod 显示时通知
    void onCallMoved(std::function<void(const std::string& call, const std::string& mod)> f) { callMoved_ = std::move(f); }

private:
    struct Building;
    struct Restoring;

    void create(const Request& r);
    void build(const std::shared_ptr<Building>& b);
    void buildNext(const std::shared_ptr<Building>& b);
    void finishBuilding(const std::shared_ptr<Building>& b);
    void openPanel(const Request& r);
    void movePanel(const Request& r);
    void setBasis(Workspace& w) const;
    void follow(Workspace& w);
    void arrangeAgain(Workspace& w);
    void rearrange();
    void adjusted(Workspace& w);
    Arrangement arranged(const Workspace& w, bool sizes) const;
    void closePanel(const Request& r);
    void close(const Request& r);
    void listWorktrees(const Request& r);
    static std::map<std::string, Json> termsOf(const Workspace& w);
    void askMachines(const std::string& method, const Json& worktrees, std::map<std::string, Json> terms, const Request& r);
    void restart(const Request& r);

    void onEvent(const Json& e);
    void termEnded(const std::string& term);
    void adopt();
    void finishRestoring(const std::shared_ptr<Restoring>& all);

    // 新建一个终端。完成之前不把新出现的终端当作无主的
    void startTerminal(std::uint64_t client, Json params, std::function<void(const std::string& term, const RequestError*)> done);
    void setCall(Panel& p, const std::string& call, const std::string& caller) const;
    void setMod(Panel& p, const Mod& mod) const;
    // what 中是 function 或 mod，可以有 input 和 call
    Panel makePanel(const Json& what);
    // 窗口打开面板时，在 params 中说明现有的面板有多大
    static Arrangement::Room roomFor(const Mod& mod, const Json& params);
    // 面板需要终端时先启动它，terminal 是启动的参数
    void prepare(const Request& r, Panel panel, Json terminal, std::function<void(Panel panel, const RequestError*)> done);
    void usePanel(const Request& r);
    void panelFailed(const Request& r);
    // failed 是刚刚不能显示的面板
    void settle(const std::string& reason, const std::string& failed = {});
    Workspace& find(const Json& params);
    std::pair<Workspace*, std::size_t> findPanel(const std::string& id);
    bool owned(const std::string& term) const;
    void dropCalls(const std::vector<std::string>& calls);
    void removePanel(Workspace& w, std::size_t index);
    void remove(const Workspace& w);
    void noteEntered(Workspace& w);
    void noteWorktree(Workspace& w, const std::string& term, const std::string& path, const std::string& project);
    void readGit(Workspace& w);
    void add(Workspace w);
    void publish(const Workspace& w);

    Hub& hub_;
    Catalog& catalog_;
    Files& files_;
    std::uint64_t nextWorkspace_ = 1, nextPanel_ = 1;
    std::list<Workspace> workspaces_;  // 按新建的顺序
    std::string current_;              // 用户最近查看的
    std::map<std::string, Json> terms_;  // 所有已知的终端及其信息
    int starting_ = 0;
    std::function<void(const std::string&)> callDropped_;
    std::function<void(const std::string&, const std::string&)> callMoved_;
};

}  // namespace cerdr
