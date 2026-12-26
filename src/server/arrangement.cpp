#include "server/arrangement.h"

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <stdexcept>

namespace cerdr {
namespace {

// 各个区域中没有指定大小的面板有多大，见 Arrangement::Size
struct Area {
    const char* name;
    double width, height;
    const char* together;  // 其中的各个位置怎样排列
};
constexpr std::array<Area, 5> kAreas = {{{"left", 250, 0, "column"},
                                         {"top", 0, 34, "row"},
                                         {"main", 0, 0, "row"},
                                         {"bottom", 0, 0.35, "row"},
                                         {"right", 0.4, 0, "column"}}};
const std::string kAny = "any";

Area areaOf(const std::string& name) {
    const auto it = std::ranges::find_if(kAreas, [&](const Area& a) { return a.name == name; });
    return it != kAreas.end() ? *it : kAreas.back();
}

bool sameThing(const Json& a, const Json& b) {
    return text(a, "function") == text(b, "function") && text(a, "mod") == text(b, "mod");
}

}  // namespace

// ---- 读取 ----

Arrangement Arrangement::read(const Json& tree) {
    Arrangement a;
    a.root_ = readNode(tree, Kind::Slot);
    normalize(a.root_);
    return a;
}

Arrangement::Node Arrangement::readNode(const Json& j, Kind parent) {
    if (!j.is_object()) throw std::runtime_error("布局中的每一项都应为一个对象");
    Node n;
    n.size = {real(j, "width", 0), real(j, "height", 0)};
    // size 是在所在那一层的方向上的大小
    if (const double size = real(j, "size", 0); size > 0) (parent == Kind::Column ? n.size.height : n.size.width) = size;
    if (n.size.width < 0 || n.size.height < 0) throw std::runtime_error("大小不能是负数");
    n.line = !j.contains("line") || flag(j, "line");
    for (const auto& [key, kind] : {std::pair("row", Kind::Row), std::pair("column", Kind::Column)}) {
        const auto it = j.find(key);
        if (it == j.end()) continue;
        if (!it->is_array() || it->empty()) throw std::runtime_error(std::string(key) + " 应为数组，其中至少有一项");
        n.kind = kind;
        for (const Json& child : *it) n.children.push_back(readNode(child, kind));
        return n;
    }
    Slot& s = n.slot;
    s.function = text(j, "function");
    s.mod = text(j, "mod");
    s.content = flag(j, "content");
    if (flag(j, "other")) s.other = kAny;
    else s.other = text(j, "other");
    if (s.function.empty() && s.mod.empty() && s.other.empty() && !s.content)
        throw std::runtime_error("布局中的每一项都要有 row、column、function、mod、other 或 content");
    s.open = flag(j, "open") ? 1 : num(j, "open", 0);
    if (const auto it = j.find("input"); it != j.end() && it->is_object()) s.input = *it;
    s.together = text(j, "together");
    if (!s.together.empty() && s.together != "row" && s.together != "column" && s.together != "tabs")
        throw std::runtime_error("together 不能是 " + s.together);
    return n;
}

Arrangement Arrangement::fromAreas(const Json& open, const Json& placements, bool frame,
                                   const std::function<std::string(const Json&)>& suggested) {
    std::map<std::string, std::vector<Node>> groups;
    // 位置和大小可以只写在 placements 中
    const auto add = [&](const Json& entry, bool opened) {
        const auto same = std::ranges::find_if(placements, [&](const Json& p) { return sameThing(p, entry); });
        const Json also = same == placements.end() ? Json::object() : *same;
        const Area area = areaOf(text(entry, "area", text(also, "area", suggested(entry))));
        std::vector<Node>& group = groups[area.name];
        const auto existing = std::ranges::find_if(group, [&](const Node& n) {
            return n.slot.function == text(entry, "function") && n.slot.mod == text(entry, "mod");
        });
        if (existing != group.end() && !frame) {
            existing->slot.open += opened;
            return;
        }
        Node n;
        n.size = {area.width, area.height};
        // 中间的分享其余的空间，不能指定大小
        if (const double size = real(entry, "size", real(also, "size", 0)); size > 0)
            for (double* side : {&n.size.width, &n.size.height})
                if (*side > 0) *side = size;
        n.slot.function = text(entry, "function");
        n.slot.mod = text(entry, "mod");
        n.slot.open = opened;
        if (const auto it = entry.find("input"); it != entry.end() && it->is_object()) n.slot.input = *it;
        group.push_back(std::move(n));
    };
    for (const Json& e : open) add(e, true);
    if (!frame)
        for (const Json& e : placements) add(e, false);
    if (frame) {
        Node content;
        content.slot.content = true;
        groups["main"].insert(groups["main"].begin(), std::move(content));
    } else {
        for (const Area& area : kAreas) {
            Node n;
            n.size = {area.width, area.height};
            n.slot.other = area.name;
            n.slot.together = area.together;
            groups[area.name].push_back(std::move(n));
        }
    }
    // 左、右占满整个高度，上方在左边的旁边，下方在中间的下面
    Arrangement a;
    Node middle = group(Kind::Column, {group(Kind::Row, groups["main"]), group(Kind::Row, groups["bottom"])});
    Node below = group(Kind::Row, {std::move(middle), group(Kind::Column, groups["right"])});
    Node beside = group(Kind::Column, {group(Kind::Row, groups["top"]), std::move(below)});
    a.root_ = group(Kind::Row, {group(Kind::Column, groups["left"], {}, false), std::move(beside)});
    normalize(a.root_);
    return a;
}

Arrangement::Node Arrangement::group(Kind kind, std::vector<Node> children, Size size, bool line) {
    Node n;
    n.kind = kind;
    n.size = size;
    n.line = line;
    n.children = std::move(children);
    return n;
}

double Arrangement::extent(const Node& n, Kind direction) {
    double size = direction == Kind::Row ? n.size.width : n.size.height;
    if (size > 0 || n.kind == Kind::Slot || n.kind == direction) return size;
    for (const Node& c : n.children) size = std::max(size, extent(c, direction));
    return size;
}

// 去掉空的层和只有一份的层，合并方向相同的相邻两层，这样同一种摆法只有一种写法
void Arrangement::normalize(Node& n) {
    if (n.kind == Kind::Slot) return;
    std::vector<Node> children;
    for (Node& c : n.children) {
        normalize(c);
        if (c.kind != Kind::Slot && c.children.empty()) continue;
        if (c.kind != n.kind || extent(c, n.kind) > 0 || !c.line) {
            children.push_back(std::move(c));
            continue;
        }
        for (Node& x : c.children) {
            if (c.size.width > 0) x.size.width = c.size.width;
            if (c.size.height > 0) x.size.height = c.size.height;
            children.push_back(std::move(x));
        }
    }
    n.children = std::move(children);
    if (n.children.size() != 1) return;
    Node only = std::move(n.children[0]);
    if (n.size.width > 0) only.size.width = n.size.width;
    if (n.size.height > 0) only.size.height = n.size.height;
    only.line = n.line;
    n = std::move(only);
}

// ---- 查找 ----

std::vector<Arrangement::Slot*> Arrangement::slots() {
    Slot* const main = &mainNode()->slot;
    std::vector<Slot*> all{main};
    std::function<void(Node&)> visit = [&](Node& n) {
        if (n.kind == Kind::Slot && &n.slot != main) all.push_back(&n.slot);
        for (Node& c : n.children) visit(c);
    };
    visit(root_);
    return all;
}

std::pair<Arrangement::Node*, std::size_t> Arrangement::parentOf(const Slot* slot) {
    std::pair<Node*, std::size_t> found{nullptr, 0};
    std::function<void(Node&)> visit = [&](Node& n) {
        for (std::size_t i = 0; i < n.children.size(); ++i) {
            if (&n.children[i].slot == slot) found = {&n, i};
            visit(n.children[i]);
        }
    };
    visit(root_);
    return found;
}

// 主体所在的位置：每一层都是第一个没有指定大小的
Arrangement::Node* Arrangement::mainNode() {
    Node* n = &root_;
    while (n->kind != Kind::Slot) {
        const auto it = std::ranges::find_if(n->children, [&](const Node& c) { return extent(c, n->kind) == 0; });
        n = it != n->children.end() ? &*it : &n->children.front();
    }
    return n;
}

// ---- 摆放 ----

void Arrangement::place(const std::string& panel, const std::string& function, const std::string& mod,
                        const std::string& area, const Room& room) {
    // 指定了 mod 的位置优先于指定了功能的。有几个时用空着的
    const auto find = [&](auto&& matches) {
        Slot* found = nullptr;
        for (Slot* s : slots())
            if (matches(*s) && (!found || (!found->panels.empty() && s->panels.empty()))) found = s;
        return found;
    };
    Slot* s = find([&](const Slot& x) { return !x.mod.empty() && x.mod == mod; });
    if (!s && !function.empty()) s = find([&](const Slot& x) { return x.mod.empty() && x.function == function; });
    if (s) return join(*s, panel, room);
    for (const std::string& where : {std::string(areaOf(area).name), kAny})
        for (Slot* other : slots())
            if (other->other == where) return put(*other, panel, function, mod);
    // layout 没有写明时，放在整个工作区的右边
    Node right;
    right.slot.other = kAny;
    right.size.width = areaOf("right").width;
    root_ = group(Kind::Row, {std::move(root_), std::move(right)});
    normalize(root_);
    put(root_.children.back().slot, panel, function, mod);
}

// 放进已有的位置。只在这时决定怎样排列，之后窗口大小变化时不再改变，以免画面突然变化
void Arrangement::join(Slot& slot, const std::string& panel, const Room& room) {
    const auto count = static_cast<double>(slot.panels.size());
    if (count > 0 && !slot.together.empty()) {
        slot.now = slot.together;
    } else if (count > 0 && slot.now != "tabs") {
        // 现有的面板合起来占的地方，平分以后每一份够不够大。每两份之间有一条线
        Size all;
        bool known = true;
        for (const std::string& p : slot.panels) {
            const auto it = room.panels.find(p);
            known = known && it != room.panels.end() && it->second.width > 0 && it->second.height > 0;
            if (!known) break;
            const Size& one = it->second;
            all.width = slot.now == "row" ? all.width + one.width + 1 : std::max(all.width, one.width);
            all.height = slot.now == "column" ? all.height + one.height + 1 : std::max(all.height, one.height);
        }
        const bool wide = (all.width - count) / (count + 1) >= room.least.width;
        const bool high = (all.height - count) / (count + 1) >= room.least.height;
        if (!known) slot.now = slot.now.empty() ? "row" : slot.now;
        else if (slot.now.empty()) slot.now = wide ? "row" : high ? "column" : "tabs";
        else if (!(slot.now == "row" ? wide : high)) slot.now = "tabs";
    }
    slot.panels.push_back(panel);
}

// 在 other 旁边为它建立一个位置，以后再打开时仍在这里
void Arrangement::put(Slot& other, const std::string& panel, const std::string& function, const std::string& mod) {
    const auto [parent, index] = parentOf(&other);
    Node& at = parent ? parent->children[index] : root_;
    Node added = at;
    added.slot.other.clear();
    added.slot.together.clear();
    added.slot.function = function;
    added.slot.mod = function.empty() ? mod : "";
    added.slot.panels = {panel};
    const Kind kind = at.slot.together == "row" ? Kind::Row : Kind::Column;
    if (parent && parent->kind == kind) {
        parent->children.insert(parent->children.begin() + static_cast<std::ptrdiff_t>(index), std::move(added));
        return;
    }
    const Node rest = at;
    at = group(kind, {std::move(added), rest}, {}, rest.line);
}

void Arrangement::placeMain(const std::string& panel, const std::string& function, const std::string& mod) {
    Node* n = mainNode();
    if (!function.empty() && n->slot.function == function) return n->slot.panels.push_back(panel);
    Node added;
    added.slot.function = function;
    added.slot.mod = function.empty() ? mod : "";
    added.slot.panels = {panel};
    const Node rest = *n;
    *n = group(Kind::Row, {std::move(added), rest}, {}, rest.line);
    normalize(root_);
}

void Arrangement::remove(const std::string& panel) {
    for (Slot* s : slots())
        if (std::erase(s->panels, panel) && s->panels.size() < 2) s->now.clear();
}

// ---- 供窗口使用 ----

Arrangement::Node Arrangement::shown(const Node& n) {
    Node out = group(n.kind, {}, n.size, n.line);
    if (n.kind != Kind::Slot) {
        for (const Node& c : n.children) out.children.push_back(shown(c));
        return out;
    }
    if (n.slot.content || n.slot.now == "tabs") return n;  // 几个标签页占同一个地方
    out.kind = n.slot.now == "column" ? Kind::Column : Kind::Row;
    for (const std::string& panel : n.slot.panels) {
        Node one;
        one.slot.panels = {panel};
        out.children.push_back(std::move(one));
    }
    return out;
}

Json Arrangement::describe() const {
    Node n = shown(root_);
    normalize(n);
    return n.kind != Kind::Slot && n.children.empty() ? Json::object() : describe(n);
}

Json Arrangement::describe(const Node& n) {
    Json j = Json::object();
    if (n.kind != Kind::Slot) {
        Json& children = j[n.kind == Kind::Row ? "row" : "column"] = Json::array();
        for (const Node& c : n.children) children.push_back(describe(c));
    } else if (n.slot.content) {
        j["content"] = true;
    } else if (n.slot.panels.size() > 1) {
        j["tabs"] = n.slot.panels;
    } else {
        j["panel"] = n.slot.panels.front();
    }
    if (n.size.width > 0) j["width"] = n.size.width;
    if (n.size.height > 0) j["height"] = n.size.height;
    if (!n.line) j["line"] = false;
    return j;
}

}  // namespace cerdr
