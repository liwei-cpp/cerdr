// 一个工作区的内容：打开了哪些面板，怎样摆放，以及怎样保存和读回。
// 只有内容，不涉及消息和进程；打开、关闭等操作在 workspaces 中。
#pragma once
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "server/arrangement.h"
#include "common/git_place.h"
#include "server/json.h"

namespace cerdr {

struct Panel {
    std::string id, function;
    std::string mod;     // 正在显示它的 mod
    std::string wanted;  // 打开时选中的 mod，它打不开时与 mod 不同
    bool switchable = false;  // 见 Choices
    bool confirms = false;  // 代替 agent 在终端里的询问，见 Choices::confirms
    std::string area;  // mod 建议的位置
    Json input = Json::object();
    int requests = 1;  // 第几次要求打开它。再次打开同样的内容时，mod 由此知道
    std::map<std::string, Json> states;  // 各个 mod 自己保存的内容
    std::string term;  // 终端面板对应的终端
    std::string call;  // 等待结果的调用，没有时为空
    std::string caller;  // 发起调用的终端，不是从终端里发起的为空
    std::string asks;  // 调用请用户做什么，即功能的名称
    bool keeps = false;  // 里面还有用户的内容，调用结束后不关闭，由窗口说明
    Json describe() const;
    void show(const std::string& terminal);  // 显示一个终端
};

// 用过的 git worktree，不论由谁新建。它可能已经删除，其余内容用到时向 git 查询
struct Worktree {
    std::string machine, path;
    std::string project;  // 主仓库所在的目录
};
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Worktree, machine, path, project)

struct Workspace {
    std::string id, name;
    // 没有终端时使用；其中的终端都结束后，是最后所在的目录
    std::string folder;
    GitPlace git;
    bool reads = false;  // git 由 files 读取。folder 来自终端时不是，它可能在其它机器上
    std::vector<Panel> panels;
    Arrangement arrangement;  // panels 怎样摆放。增减时只由 insert 和 take 一起修改
    std::string layout;       // 按哪个 layout 摆放
    Json basis;               // 当时的 Choices::basis
    std::string main;         // 以它为主体，不使用 layout 时，是那个面板
    bool adjusted = false;    // 用户调整过
    bool local = false;       // 调整只影响这个工作区，没有保存
    std::vector<Worktree> worktrees;  // 按开始使用的顺序
    // room 用来决定同一个位置有几个面板时怎样排列
    void insert(Panel p, const Arrangement::Room& room);
    void insertMain(Panel p);  // 作为主体
    void take(std::size_t index);
    Json describe() const;
    Json describe(const Panel& p) const;  // 有没有标题栏与其它面板有关
    bool hasTerminal() const;
    // 记下用过的 worktree，返回是不是第一次用
    bool used(Worktree worktree);

    // 重启后可以恢复的内容，没有可以恢复的面板时为空。terms 是所有终端的信息
    Json save(const std::map<std::string, Json>& terms) const;
    // 读回 save 的内容，不对时抛出异常。终端面板还没有终端，terminals 中是面板和它保存的终端
    static Workspace load(const Json& saved, std::vector<std::pair<std::string, Json>>& terminals);
};

}  // namespace cerdr
