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

class Arrangement {
public:
    // 希望的大小：大于 1 是像素，否则是所在那一层的比例。0 表示不指定，分享其余的空间
    struct Size {
        double width = 0, height = 0;
    };
    // 一个位置
    struct Slot {
        std::string function, mod;
        std::string other;               // 不为空时，是没有单独位置的 mod 所在的地方，值是区域，any 表示全部
        bool content = false;            // 窗口中显示工作区的地方
        int open = 0;                    // 新建工作区时打开几个面板
        Json input = Json::object();     // 打开时的输入
        // 有几个面板时怎样排列：row 左右，column 上下，tabs 标签页，为空时打开第二个面板时决定。
        // 对于 other，是其中各个位置的排列方向
        std::string together;
        std::string now;                  // 现在的排列，只有一个面板时为空
        std::vector<std::string> panels;  // 其中的面板
    };
    // 决定怎样排列时需要知道的：各个面板现在的大小（像素），以及新的面板至少要多大
    struct Room {
        std::map<std::string, Size> panels;
        Size least;
    };

    // 读取 layout 文件中的树。格式有错误时抛出 std::runtime_error，说明供用户查看
    static Arrangement read(const Json& tree);
    // 读取以区域（left、main、right、top、bottom）表示的旧格式。open 是一开始就打开的，placements 只指定位置。
    // suggested 是没有写区域时使用的。frame 为真时是整个窗口的布局，main 中有工作区
    static Arrangement fromAreas(const Json& open, const Json& placements, bool frame,
                                 const std::function<std::string(const Json& entry)>& suggested);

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

private:
    enum class Kind { Slot, Row, Column };
    struct Node {
        Kind kind = Kind::Slot;
        Size size;
        bool line = true;  // 与后一个之间留一条线
        Slot slot;
        std::vector<Node> children;
    };
    static Node readNode(const Json& j, Kind parent);
    static Node group(Kind kind, std::vector<Node> children) { return group(kind, std::move(children), Size{}, true); }
    static Node group(Kind kind, std::vector<Node> children, Size size, bool line);
    static void normalize(Node& n);
    static Node shown(const Node& n);  // 去掉没有打开的位置，每个面板一份
    static Json describe(const Node& n);
    // 在某个方向上希望的大小，0 表示分享其余的空间
    static double extent(const Node& n, Kind direction);
    // 某个位置所在的一层，以及它是其中的第几个。它就是整棵树时，层为空
    std::pair<Node*, std::size_t> parentOf(const Slot* slot);
    Node* mainNode();
    static void join(Slot& slot, const std::string& panel, const Room& room);
    void put(Slot& other, const std::string& panel, const std::string& function, const std::string& mod);

    Node root_;
};

}  // namespace cerdr
