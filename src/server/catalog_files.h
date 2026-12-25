// 从文件读取功能、mod、layout、触发规则和设置，检查格式，并决定由哪个 mod 提供功能、显示在哪里。
// 只有数据和规则，不涉及网络，可以在工作线程中运行。格式见 docs/mod-design.md。
#pragma once
#include <compare>
#include <map>
#include <string>
#include <vector>

#include "server/json.h"

namespace cerdr {

struct Mod {
    std::string id, title, icon, main, placement, scope;
    std::string dir;       // 所在目录的绝对路径
    std::string revision;  // 目录中的文件有变化时随之变化
    std::vector<std::string> provides;
    bool multiple = false, background = false, bundled = false;

    bool canProvide(const std::string& function) const;
    bool perWindow() const { return scope == "window"; }
};

struct CatalogDirs {
    std::string bundled, config;
};

// 用户从菜单打开过的 mod，显示在工具栏上。位置不变，used 最小的最先被替换
struct Recent {
    std::string mod;
    int used = 0;
    bool operator==(const Recent&) const = default;
};

struct Placement {
    std::string area;
    int size = 0;  // 0 表示使用默认大小
};

struct CatalogData {
    std::vector<Mod> mods;                  // 按安装顺序，自带的在最后
    std::map<std::string, Json> functions;  // id → 定义
    Json layout = Json::object(), settings = Json::object();
    std::string layoutDir;                 // layout 文件所在的目录，其中的图标相对于它
    std::map<std::string, Json> triggerFiles;  // 文件 → 其中有效的规则
    Json triggers = Json::array();         // 合并后的规则，优先的在前
    std::vector<std::string> problems;   // 供用户查看的错误说明
    std::vector<std::string> installed;  // 用户安装的 mod，按安装顺序，包括暂时有错误的

    // 用来发现变化的目录。同名目录可能被删除后重建，因此带上编号
    struct Folder {
        std::string path;
        unsigned long inode;
        auto operator<=>(const Folder&) const = default;
    };
    std::vector<Folder> folders;

    const Mod* mod(const std::string& id) const;
    // 能提供某个功能的 mod，应当优先使用的在前
    std::vector<const Mod*> providers(const std::string& function) const;
    Placement place(const std::string& function, const Mod& mod) const;
    // 用户能否从工具栏和菜单中打开。组成窗口框架的不能，例如列表
    bool openable(const Mod& mod) const;
    void markUsed(std::vector<Recent>& recent, const std::string& mod) const;
    Json describe(const std::vector<Recent>& recent) const;

private:
    Json toolbar(const std::vector<Recent>& recent) const;
    const Mod* chosen(const Json& entry) const;  // layout 中的一项由哪个 mod 显示
};

// 内容有错误时使用 previous 中的版本。safe 为真时只读取自带的内容
CatalogData readCatalog(const CatalogDirs& dirs, const CatalogData& previous, bool safe);

}  // namespace cerdr
