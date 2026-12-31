// 面板怎样摆放：一棵切分树，每一层左右分或者上下分，末端是“位置”。
// 位置对应一个功能或 mod，没有打开面板时不占空间，再次打开时仍回到原处。
// 只有规则，不涉及像素、网络和文件；窗口按照 describe() 的结果计算像素。见 docs/mod-design.md 第 5 节。
#pragma once
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "server/json.h"

namespace cerdr {

// 交给窗口的一张图片
inline Json pictureOf(const std::string& path, const std::string& fit) {
    return {{"path", path}, {"fit", fit.empty() ? "cover" : fit}};
}

// 去掉切分树中的图片：只换图片时，摆放没有变
Json withoutPictures(Json tree);

class Arrangement {
public:
    // 希望的大小：大于 1 是像素，否则是所在那一层的比例。0 表示不指定，分享其余的空间
    struct Size {
        double width = 0, height = 0;
    };
    // 一个位置
    struct Slot {
        std::string function, mod;
        std::string image, fit;          // 显示在这里的面板后面的图片，以及怎样铺
        std::string other;               // 不为空时，是没有单独位置的 mod 所在的地方，值是区域，any 表示全部
        bool content = false;            // 窗口中显示工作区的地方
        int open = 0;                    // 新建工作区时打开几个面板
        Json input = Json::object();     // 打开时的输入
        // 有几个面板时怎样排列：row 左右，column 上下，tabs 标签页，为空时打开第二个面板时决定。
        // 对于 other，是其中各个位置的排列方向
        std::string together;
        std::string now;                  // 现在的排列，只有一个面板时为空
        std::vector<std::string> panels;  // 其中的面板
        std::map<std::string, Size> sizes;  // 左右或上下排列时，用户调整过的大小
        // 从几个面板中拖出来的一个，只属于这个工作区。空了就去掉，也不放进别的面板
        bool own = false;
    };
    // 决定怎样排列时需要知道的：各个面板现在的大小（像素），以及新的面板至少要多大
    struct Room {
        std::map<std::string, Size> panels;
        Size least;
    };

    // 读取 layout 文件中的树。格式有错误时抛出 std::runtime_error，说明供用户查看
    static Arrangement read(const Json& tree);

    // 全部位置，主体在前，其余从左到右、从上到下。摆放面板后，之前取得的不能再使用
    std::vector<Slot*> slots();

    // 摆放一个面板。area 是 mod 建议的区域，layout 没有提到它时使用。
    // 同一个位置已经有面板时，按 room 决定怎样排列，不知道大小时左右排列
    void place(const std::string& panel, const std::string& function, const std::string& mod, const std::string& area,
               const Room& room);
    // 作为主体摆放，不管 layout 怎样写
    void placeMain(const std::string& panel, const std::string& function, const std::string& mod);
    void remove(const std::string& panel);

    // 供窗口绘制：只有打开了面板的位置，每个面板一项，格式见 docs/protocol.md。没有时为空对象
    Json describe() const;

    // 以下是用户的调整。做不到时返回 false，什么都不改变。
    // 拖动分界线：path 是 describe() 中的一层，依次是各层中的次序；pixels 是其中每一份现在的大小，gap 是它们之间的距离，
    // 为 0 时是一条线
    bool resize(const std::vector<std::size_t>& path, const std::vector<double>& pixels, double gap);
    // 把面板拖到 to 的 edge（left、right、top、bottom），to 为空时是整个工作区的边缘。
    // edge 为 center 时与 to 排成标签页，只用于做同一件事的面板
    bool move(const std::string& panel, const std::string& to, const std::string& edge);

    // 收起某个位置所在的一列：describe() 中它的宽度换成 width 像素，不能拖动，原来的大小不变，也不写进 save()。
    // 返回它在主体的哪一边，left 或 right；不在旁边单独的一列时为空，什么都不改变
    std::string fold(const Slot* slot, double width);

    // 写成 layout 文件中的切分树：全部位置，不含面板，也不含只属于这个工作区的位置
    Json save() const;
    // 完整的内容，包括面板和只属于这个工作区的位置，供重启后恢复
    Json whole() const;
    static Arrangement fromWhole(const Json& whole);
    // 同一个位置有几个面板时，照 old 中的样子排列；sizes 为真时大小也相同
    void keep(const Arrangement& old, bool sizes);
    // 图片换成 layout 中同一个位置的。except 是不按 layout 摆放的面板。有变化时返回 true
    bool takePictures(Arrangement layout, const std::string& except = {});

private:
    enum class Kind { Slot, Row, Column };
    struct Node {
        Kind kind = Kind::Slot;
        Size size;
        bool line = true;  // 与后一个之间留一条线
        double folded = 0;  // 收起时的宽度，0 表示没有收起
        Slot slot;
        std::vector<Node> children;
        Size* origin = nullptr;  // 只用于 shown 的结果：调整它的大小时应当修改哪里
    };
    static Node readNode(const Json& j, Kind parent);
    static Node group(Kind kind, std::vector<Node> children) { return group(kind, std::move(children), Size{}, true); }
    static Node group(Kind kind, std::vector<Node> children, Size size, bool line);
    static void normalize(Node& n);
    static Node shown(Node& root);  // 去掉没有打开的位置，每个面板一份
    static Node expand(Node& n);
    static void settle(Node& n);
    static void loosen(Node& n, Kind direction);
    static double& side(Size& s, Kind direction) { return direction == Kind::Row ? s.width : s.height; }
    static bool visible(const Node& n);
    static bool hasRest(const Node& layer);  // 显示的几份中，有没有占用其余空间的
    static Json describe(const Node& n);
    static void clean(Node& n);
    static Json describeSlot(const Slot& s);
    static void fill(Node& n, const Json& j);
    static Json write(const Node& n, const std::function<Json(const Node&)>& slot);
    // 在某个方向上希望的大小，0 表示分享其余的空间
    static double extent(const Node& n, Kind direction);
    // 某个位置所在的一层，以及它是其中的第几个。它就是整棵树时，层为空
    std::pair<Node*, std::size_t> parentOf(const Slot* slot);
    Node* mainNode();
    Slot* slotOf(const std::string& panel);
    Node take(const Slot* slot);
    void split(const Slot* slot);
    static void join(Slot& slot, const std::string& panel, const Room& room);
    void put(Slot& other, const std::string& panel, const std::string& function, const std::string& mod);

    Node root_;
};

}  // namespace cerdr
