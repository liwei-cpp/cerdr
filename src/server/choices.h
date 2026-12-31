// 用户的选择，以及由此决定：由哪个 mod 提供功能、显示在哪里、工具栏上有什么。
// 只有规则，不涉及网络和文件，见 docs/mod-design.md 第 5、6 节。其它模块和窗口都不重复这些规则。
#pragma once
#include <map>
#include <string>
#include <vector>

#include "server/arrangement.h"
#include "server/catalog_data.h"

namespace cerdr {

class Choices {
public:
    explicit Choices(const CatalogData& data) : data_(data) {}

    // 能提供某个功能的 mod，应当优先使用的在前：固定使用的、最近为它选过的、按安装顺序的、自带的、
    // 为别的 layout 安装的。打不开的在最后
    std::vector<const Mod*> providers(const std::string& function) const;
    // 由哪个 mod 提供功能。指定了 mod 时就是它。没有安装，或者它不提供这个功能时为空
    const Mod* choose(const std::string& function, const std::string& mod = {}) const;
    // 某个 mod 打不开时改用哪个，没有时为空
    const Mod* instead(const std::string& function, const std::string& mod) const;
    // 已经安装，并且没有发现打不开
    bool usable(const std::string& mod) const;
    // 新的工作区怎样摆放面板。由 layout 决定，用户调整过时照调整后的
    Arrangement arrangement() const { return arrangement("workspace"); }
    // 用户调整了工作区或整个窗口。每个 layout 的每种摆法各记一份，layout 文件改过以后不再使用。只换图片不算
    void adjust(const Arrangement& workspace) { adjust("workspace", workspace); }
    bool resizeWindow(const std::vector<std::size_t>& path, const std::vector<double>& pixels);
    bool adjusted() const { return adjustment("workspace") || adjustment("window"); }
    // 工作区现在按什么摆放。origin 是 layout 写的，不含图片，变化时说明换了 layout，或者它的摆法变了；
    // basis 还包括用户的调整
    Json origin() const { return {data_.layoutId, source("workspace")}; }
    Json basis() const;
    void restore(const std::string& layout);  // 恢复成 layout 写的样子
    Json layout() const;  // 可以保存为新的 layout 文件的内容，包括用户的调整
    // 正在使用的 layout 缺少 mod，还没有问过用户要不要安装
    bool asks() const;
    void markAsked();
    // 记下正在使用的 layout 用到的、已经安装的 mod：用户以后卸载它们时不必再问。有变化时返回 true
    bool noteInstalled();
    // 打开另一个能做同一件事的 mod 时，由它代替这个面板，而不是再打开一个。
    // 能打开多个的除外：两个终端是两件事
    bool switchable(const std::string& function, const Mod& mod) const {
        return !function.empty() && !mod.multiple && mod.inWorkspace();
    }
    // 用户能否从工具栏和菜单中打开。组成窗口框架的不能，例如列表
    // 功能代替 agent 在终端里的询问（"confirm": true），只在有人等待时打开，用户不能自己打开
    bool confirms(const std::string& function) const;
    bool openable(const Mod& mod) const;
    // 语言支持。每种文件只有一个，由优先的 mod 决定；不再处理任何文件的不在其中
    Json languages() const;
    Json toolbar() const;
    // layout 已经为它指定了按钮。它的功能都有按钮时也算，换用它在标题栏上进行，不需要第二个按钮
    bool hasButton(const Mod& mod) const;
    // 整个窗口共用的面板：panels 中每一项有 function 和 mod（没有时为空），tree 是怎样摆放，
    // 其中的面板用在 panels 中的次序表示；side 是工作区列表所在的一列在哪一边，为空时不能收起
    Json window() const;
    // 列表所在的一列收起，只留很窄的一条。各个 layout 共用
    void fold(bool on) { folded_ = on; }
    bool folded() const { return folded_; }

    // 每个面板上都有的：标题栏，以及依次画在面板上层的
    const Mod* bar() const;
    std::vector<std::string> effects() const;
    // 整个窗口或者整个工作区后面的图片，没有时为空对象
    Json backdrop(const std::string& part) const;
    // 相邻两个面板之间的距离，为 0 时是一条线
    double gap() const;
    // 没有安装 layout 在这里指定的 mod 时由谁代替，没有时为空
    const Mod* instead(const LayoutInfo::Missing::Place& place) const;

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
    const LayoutInfo* current() const;  // 正在使用的 layout，安全模式下为空
    // 组成窗口框架的 mod，例如列表和标题栏，用在别的 layout 里，正在使用的没有用到。用户不能在界面上
    // 换用它们，因此为一个 layout 安装的，不能改变别的 layout
    bool elsewhere(const Mod& mod) const;
    const Failure* failure(const std::string& mod) const;  // 文件改过以后不再算
    const Mod* chosen(const Json& entry) const;            // layout 中的一项由哪个 mod 显示
    // part 是 layout 中的 workspace 或 window
    Arrangement arrangement(const std::string& part) const;
    Arrangement original(const std::string& part) const;  // 不含用户的调整
    Json source(const std::string& part) const;
    const Json* adjustment(const std::string& part) const;
    void adjust(const std::string& part, const Arrangement& a);
    Arrangement window(Json& panels, std::string& side) const;

    const CatalogData& data_;
    std::vector<Recent> recent_;
    std::map<std::string, std::vector<std::string>> chosen_;  // 功能 → 为它选过的 mod，最近的在前
    std::map<std::string, std::string> pinned_;               // 功能 → 固定使用的 mod，卸载后仍保留
    std::map<std::string, Failure> failures_;
    struct Adjustment {
        Json from, tree;  // 调整时 layout 中是怎样写的；调整后的切分树
    };
    // layout → 其中的部分 → 各种摆法的调整，最近的在后
    std::map<std::string, std::map<std::string, std::vector<Adjustment>>> adjusted_;
    std::map<std::string, std::vector<std::string>> asked_;  // layout → 问过要不要安装的，以及装过的 mod
    bool folded_ = false;
};

}  // namespace cerdr
