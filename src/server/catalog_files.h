// 从文件读取功能、mod、layout 和设置，检查格式，并决定由哪个 mod 提供功能、显示在哪里。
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

struct Placement {
    std::string area;
    int size = 0;  // 0 表示使用默认大小
};

struct CatalogData {
    std::vector<Mod> mods;                  // 按安装顺序，自带的在最后
    std::map<std::string, Json> functions;  // id → 定义
    Json layout = Json::object(), settings = Json::object();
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
    Json describe() const;
};

// 内容有错误时使用 previous 中的版本。safe 为真时只读取自带的内容
CatalogData readCatalog(const CatalogDirs& dirs, const CatalogData& previous, bool safe);

}  // namespace cerdr
