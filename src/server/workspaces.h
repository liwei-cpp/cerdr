// 工作区：每个工作区打开了哪些面板，以及其中 mod 的状态。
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

namespace cerdr {

class Workspaces {
public:
    Workspaces(Hub& hub, const Catalog& catalog, Files& files);

private:
    struct Panel {
        std::string id, function, mod, area;
        int size = 0;
        Json input = Json::object(), state;
        std::string term;  // 终端面板对应的终端
        Json describe() const;
    };
    struct Workspace {
        std::string id, name;
        // 没有终端时使用；其中的终端都结束后，是最后所在的目录
        std::string folder;
        GitPlace git;
        std::vector<Panel> panels;
        Json describe() const;
        bool hasTerminal() const;
    };
    struct Building;

    void create(const Request& r);
    void buildNext(const std::shared_ptr<Building>& b);
    void finishBuilding(const std::shared_ptr<Building>& b);
    void openPanel(const Request& r);
    void closePanel(const Request& r);
    void close(const Request& r);
    void restart(const Request& r);

    void onEvent(const Json& e);
    void termEnded(const std::string& term);
    void adopt();

    // 新建一个终端。完成之前不把新出现的终端当作无主的
    void startTerminal(const Request& r, Json params, std::function<void(const std::string& term, const RequestError*)> done);
    const Mod& choose(const std::string& function, const std::string& mod) const;
    Panel makePanel(const std::string& function, const Mod& mod);
    Workspace& find(const Json& params);
    std::pair<Workspace*, std::size_t> findPanel(const std::string& id);
    bool owned(const std::string& term) const;
    void removePanel(Workspace& w, std::size_t index);
    void add(Workspace w);
    void publish(const Workspace& w);

    Hub& hub_;
    const Catalog& catalog_;
    Files& files_;
    std::uint64_t nextWorkspace_ = 1, nextPanel_ = 1;
    std::list<Workspace> workspaces_;  // 按新建的顺序
    std::string current_;              // 用户最近查看的
    std::map<std::string, Json> terms_;  // 所有已知的终端及其信息
    int starting_ = 0;
};

}  // namespace cerdr
