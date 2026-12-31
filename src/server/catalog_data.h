// 读到的功能、mod、layout、触发规则和设置，只有数据。由 catalog_files 从文件填写，choices 和 catalog 使用。
// 格式见 docs/mod-design.md。
#pragma once
#include <compare>
#include <map>
#include <string>
#include <vector>

#include "server/json.h"

namespace cerdr {

struct Mod {
    std::string id, title, icon, main, area, scope;  // area 是建议的位置
    std::string description;  // 能干什么，可能为空
    std::string dir;       // 所在目录的绝对路径
    std::string revision;  // 目录中的文件有变化时随之变化
    std::string plugin, pluginRevision;  // C++ 部分所在的子目录，没有时为空；其中的文件有变化时随之变化
    std::vector<std::string> provides;
    bool multiple = false, bundled = false;
    Json options = Json::object();  // 能调整的选项：名称 → 定义，都有 default
    Json parts = Json::object();    // 能调整的部件：名称 → 说明，见 style_files.h
    Json languages = Json::array();  // 语言支持，内容与 mod.json 中的相同
    Json texts = Json::object();     // 它的界面用的译文：原文 → 译文。上面的名称和说明已经换成译文
    // 至少要多大才好用，决定同时打开几个时怎样排列。按像素，或者按终端的列数和行数，后者不为 0 时优先
    double minWidth = 0, minHeight = 0;
    int minColumns = 0, minRows = 0;

    bool canProvide(const std::string& function) const;
    bool perWindow() const { return scope == "window"; }
    bool hasInterface() const { return !main.empty(); }  // 语言支持没有界面，不能打开
    // 能作为工作区中的面板。其余的组成窗口框架：整个窗口共用的，以及每个面板的标题栏
    bool inWorkspace() const { return scope == "workspace" && hasInterface(); }
    bool onPanel() const { return scope == "panel"; }  // 标题栏，每个面板上各有一份
    // layout 的效果：只影响样子，画在每个面板上层。像 mod 一样加载，但不是用户安装的，只属于正在使用的 layout
    bool isEffect() const { return scope == "effect"; }
};

// 可以选用的一个 layout：<名称>.json，或者文件夹 <名称>/layout.json，图片和声音放在其中
struct LayoutInfo {
    // 用到、但是没有安装的 mod。from 是从哪里取得，layout 没有写时为空
    struct Missing {
        // 用在 layout 的哪一部分，以及那里写明的功能，没有写时为空
        struct Place {
            std::string part, function;
            bool operator==(const Place&) const = default;
        };
        std::string mod, from;
        std::vector<Place> places;
    };
    std::string id, title, file;
    std::string problem;  // 不能使用的原因
    std::vector<Missing> missing;
    std::vector<std::string> installed;  // 用到、由用户安装的 mod
};

// 一个 mod 现在的样子，见 docs/mod-design.md 第 5 节“mod 的样式”
struct ModStyle {
    std::string icon, iconRevision;  // 绝对路径，没有时为空；文件的内容可能有变化时，版本随之变化
    bool ownIcon = false;            // 图标是用户自己选的，不是 mod 或者 layout 的
    std::string from;                // 最优先的一处写在哪里：layout、user（用户为这个 layout 选用的）、settings，都没有时为空
    struct Earlier {
        std::string version, icon;  // 所在文件夹的名称；其中的图标，绝对路径，没有时为空
    };
    std::vector<Earlier> earlier;  // 用户为这个 layout 用过、已经收起来的，新的在前
    Json options = Json::object();   // 与 Mod::options 相同，另有 value：现在的值，是文件时还有 revision
    Json parts = Json::object();     // 部件的名称 → 为它写明的样子，没有写的部件不在其中
    Json looks = Json::object();     // 部件的名称 → 最后的样子，包括公用控件的，以及照着公用控件的
};

struct CatalogDirs {
    std::string bundled, config;
    std::string language;  // 名称和说明用哪种语言的译文，见 common/language.h
};

struct CatalogData {
    std::vector<Mod> mods;                  // 按安装顺序，自带的在最后，然后是 layout 的效果
    std::map<std::string, Json> functions;  // id → 定义
    struct Original {
        Json definition;  // 名称和说明是原文，不随界面的语言变化
        bool bundled;
    };
    std::map<std::string, Original> originals;  // 与 functions 相同
    // layout 总有 window 和 workspace 两部分，都是切分树
    Json layout = {{"window", {{"content", true}}}, {"workspace", {{"other", true}}}}, settings = Json::object();
    std::string layoutId;                  // 正在使用的 layout。安全模式下为空，不使用也不保存用户的调整
    std::string layoutFile;                // 它的文件，其中的图标和声音相对于文件所在的目录
    std::string layoutRevision;            // 它是文件夹时，其中的文件有变化时随之变化
    // 它的参数，按文件中的次序。每一项是定义，另有 id、value（现在的值）和 texts（values 中的每一个怎样显示）。
    // layout 中的内容已经按它们选好
    Json layoutOptions = Json::array();
    // 公用控件：不是 mod，不在 mods 中，但它的样式与 mod 的写法、保存和生成都相同
    static constexpr const char* kControls = "controls";
    static constexpr const char* kOptionsFile = "options.json";  // 用户选的 layout 参数，在 styles/<layout> 中
    Mod controls;
    std::map<std::string, ModStyle> styles{{kControls, {}}};  // 每个 mod，以及公用控件，现在的样子
    Json layoutStyles = Json::object();        // 其中由 layout 和用户为它选用的样式决定的部分，路径是绝对的，另存时使用
    std::map<std::string, Json> styleFiles;    // 用户为这个 layout 选用的样式，文件 → 内容
    std::vector<LayoutInfo> layouts;       // 可以选用的全部，自带的在前。安全模式下只有自带的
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
    const Mod* styled(const std::string& id) const;  // 能有样式的：mod，或者公用控件
    std::string besideLayout(const std::string& path) const;  // layout 中写的路径，换成绝对路径
};

}  // namespace cerdr
