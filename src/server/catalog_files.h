// 从文件读取功能、mod、layout、触发规则和设置，并检查格式。怎样选择和摆放由 choices 决定。
// 不涉及网络，可以在工作线程中运行。格式见 docs/mod-design.md。
#pragma once
#include <compare>
#include <map>
#include <string>
#include <vector>

#include "server/json.h"

namespace cerdr {

struct Mod {
    std::string id, title, icon, main, area, scope;  // area 是建议的位置
    std::string dir;       // 所在目录的绝对路径
    std::string revision;  // 目录中的文件有变化时随之变化
    std::string plugin, pluginRevision;  // C++ 部分所在的子目录，没有时为空；其中的文件有变化时随之变化
    std::vector<std::string> provides;
    bool multiple = false, bundled = false;
    // 至少要多大才好用，决定同时打开几个时怎样排列。按像素，或者按终端的列数和行数，后者不为 0 时优先
    double minWidth = 0, minHeight = 0;
    int minColumns = 0, minRows = 0;

    bool canProvide(const std::string& function) const;
    bool perWindow() const { return scope == "window"; }
    // 能作为工作区中的面板。其余的组成窗口框架：整个窗口共用的，以及每个面板的标题栏
    bool inWorkspace() const { return scope == "workspace"; }
    bool onPanel() const { return scope == "panel"; }  // 每个面板上各有一份，由 layout 决定用哪些
};

struct CatalogDirs {
    std::string bundled, config;
};

struct CatalogData {
    std::vector<Mod> mods;                  // 按安装顺序，自带的在最后
    std::map<std::string, Json> functions;  // id → 定义
    // layout 总有 window 和 workspace 两部分，都是切分树
    Json layout = {{"window", {{"content", true}}}, {"workspace", {{"other", true}}}}, settings = Json::object();
    std::string layoutId;                  // 正在使用的 layout。安全模式下为空，不使用也不保存用户的调整
    std::string layoutDir;                 // layout 文件所在的目录，其中的图标相对于它
    std::map<std::string, Json> triggerFiles;  // 文件 → 其中有效的规则
    Json triggers = Json::array();         // 合并后的规则，优先的在前
    std::map<std::string, std::string> sounds;  // 状态 → 声音文件，不播放的状态不在其中
    Json theme;                                 // 全部颜色和字体，见 themes.h
    std::map<std::string, Json> themeFiles;     // 用到的主题文件，名称 → 内容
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
};

// 内容有错误时使用 previous 中的版本。safe 为真时只读取自带的内容
CatalogData readCatalog(const CatalogDirs& dirs, const CatalogData& previous, bool safe);

// 把 layout 保存为用户的文件，并在 settings.json 中改用它。返回错误说明，成功时为空
std::string writeLayout(const CatalogDirs& dirs, const std::string& id, const Json& layout);

}  // namespace cerdr
