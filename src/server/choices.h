// 用户的选择，以及由此决定：由哪个 mod 提供功能、显示在哪里、工具栏上有什么。
// 只有规则，不涉及网络和文件，见 docs/mod-design.md 第 5、6 节。其它模块和窗口都不重复这些规则。
#pragma once
#include <map>
#include <string>
#include <vector>

#include "server/arrangement.h"
#include "server/catalog_files.h"

namespace cerdr {

class Choices {
public:
    explicit Choices(const CatalogData& data) : data_(data) {}

    // 能提供某个功能的 mod，应当优先使用的在前：固定使用的、最近为它选过的、按安装顺序的、自带的。
    // 打不开的在最后
    std::vector<const Mod*> providers(const std::string& function) const;
    // 由哪个 mod 提供功能。指定了 mod 时就是它。没有安装，或者它不提供这个功能时为空
    const Mod* choose(const std::string& function, const std::string& mod = {}) const;
    // 某个 mod 打不开时改用哪个，没有时为空
    const Mod* instead(const std::string& function, const std::string& mod) const;
    // 已经安装，并且没有发现打不开
    bool usable(const std::string& mod) const;
    // 新的工作区怎样摆放面板。由 layout 决定，用户调整过时照调整后的
    Arrangement arrangement() const { return arrangement("workspace"); }
    // 用户调整了工作区或整个窗口。每个 layout 各记一份，layout 文件改过以后不再使用
    void adjust(const Arrangement& workspace) { adjust("workspace", workspace); }
    bool resizeWindow(const std::vector<std::size_t>& path, const std::vector<double>& pixels);
    bool adjusted() const { return adjustment("workspace") || adjustment("window"); }
    Json basis() const;  // 工作区现在按什么摆放，有变化时说明换了 layout 或者调整过
    void restore(const std::string& layout) { adjusted_.erase(layout); }  // 恢复成 layout 写的样子
    Json layout() const;  // 可以保存为新的 layout 文件的内容，包括用户的调整
    // 面板上方有没有标题栏。窗口框架自己的界面没有，例如菜单
    bool titled(const Mod& mod) const { return mod.bar && mod.inWorkspace(); }
    // 打开另一个能做同一件事的 mod 时，由它代替这个面板，而不是再打开一个。
    // 能打开多个的除外：两个终端是两件事
    bool switchable(const std::string& function, const Mod& mod) const {
        return !function.empty() && !mod.multiple && mod.inWorkspace();
    }
    // 用户能否从工具栏和菜单中打开。组成窗口框架的不能，例如列表
    // 功能代替 agent 在终端里的询问（"confirm": true），只在有人等待时打开，用户不能自己打开
    bool confirms(const std::string& function) const;
    bool openable(const Mod& mod) const;
    Json toolbar() const;
    // layout 已经为它指定了按钮。它的功能都有按钮时也算，换用它在标题栏上进行，不需要第二个按钮
    bool hasButton(const Mod& mod) const;
    // 整个窗口共用的面板：panels 中每一项有 function 和 mod（没有时为空），tree 是怎样摆放，
    // 其中的面板用在 panels 中的次序表示
    Json window() const;

    // 用户主动打开了一个 mod
    void markUsed(const std::string& mod);
    // 用户选择由它提供某个功能
    void markChosen(const std::string& function, const std::string& mod);
    // 以后总用它提供某个功能，为空时取消
    void pin(const std::string& function, const std::string& mod);
    std::string pinned(const std::string& function) const;
    // 窗口打不开某个版本的 mod。kept 表示仍在显示它的上一个版本，不必换成别的
    void markFailed(const std::string& mod, const std::string& revision, const std::string& message, bool kept);
    std::string problem(const std::string& mod) const;  // 为什么不能用，能用时为空
    void forgetFailure(const std::string& mod) { failures_.erase(mod); }  // 用户要求再试一次
    std::vector<std::string> problems() const;  // 打不开的、固定使用但已经卸载的，供用户查看

    void load(const Json& state);
    void save(Json& state) const;

private:
    // 用户从菜单打开过的 mod，显示在工具栏上。位置不变，used 最小的最先被替换
    struct Recent {
        std::string mod;
        int used = 0;
    };
    struct Failure {
        std::string revision, message;
        bool kept = false;
    };
    const Failure* failure(const std::string& mod) const;  // 文件改过以后不再算
    const Mod* chosen(const Json& entry) const;            // layout 中的一项由哪个 mod 显示
    // part 是 layout 中的 workspace 或 window
    Arrangement arrangement(const std::string& part) const;
    Arrangement original(const std::string& part) const;  // 不含用户的调整
    Json source(const std::string& part) const;
    const Json* adjustment(const std::string& part) const;
    void adjust(const std::string& part, const Arrangement& a);
    Arrangement window(Json& panels) const;

    const CatalogData& data_;
    std::vector<Recent> recent_;
    std::map<std::string, std::vector<std::string>> chosen_;  // 功能 → 为它选过的 mod，最近的在前
    std::map<std::string, std::string> pinned_;               // 功能 → 固定使用的 mod，卸载后仍保留
    std::map<std::string, Failure> failures_;
    struct Adjustment {
        Json from, tree;  // 调整时 layout 中是怎样写的；调整后的切分树
    };
    std::map<std::string, std::map<std::string, Adjustment>> adjusted_;  // layout → 其中的部分
};

}  // namespace cerdr
