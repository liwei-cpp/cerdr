#include "server/arrangement.h"

#include <algorithm>
#include <functional>
#include <map>
#include <stdexcept>
#include <utility>

#include "common/say.h"

namespace cerdr {
namespace {

const std::string kAny = "any";
constexpr double kRestWidth = 0.4;  // layout 没有写 other 时，没有提到的 mod 有多宽

}  // namespace

// ---- 读取 ----

Arrangement Arrangement::read(const Json& tree) {
    Arrangement a;
    a.root_ = readNode(tree, Kind::Slot);
    // 写在最外层的图片在整个区域的后面，不随面板移动，由 choices 直接从 layout 中读取
    a.root_.slot.image.clear();
    a.root_.slot.fit.clear();
    normalize(a.root_);
    return a;
}

Arrangement::Node Arrangement::readNode(const Json& j, Kind parent) {
    if (!j.is_object()) throw std::runtime_error(say("布局中的每一项都应为一个对象"));
    Node n;
    n.size = {real(j, "width", 0), real(j, "height", 0)};
    // size 是在所在那一层的方向上的大小
    if (const double size = real(j, "size", 0); size > 0) (parent == Kind::Column ? n.size.height : n.size.width) = size;
    if (n.size.width < 0 || n.size.height < 0) throw std::runtime_error(say("大小不能是负数"));
    n.line = !j.contains("line") || flag(j, "line");
    if (const std::string fit = text(j, "fit"); !fit.empty() && fit != "cover" && fit != "contain" && fit != "stretch" && fit != "tile")
        throw std::runtime_error(say("fit 不能是 {}，可以用 cover、contain、stretch 或 tile", fit));
    for (const auto& [key, kind] : {std::pair("row", Kind::Row), std::pair("column", Kind::Column)}) {
        const auto it = j.find(key);
        if (it == j.end()) continue;
        if (!it->is_array() || it->empty()) throw std::runtime_error(say("{} 应为数组，其中至少有一项", key));
        n.kind = kind;
        for (const Json& child : *it) {
            if (child.is_object() && child.contains("image") && (child.contains("row") || child.contains("column")))
                throw std::runtime_error(say("image 只能写在最外层，或者某一个位置上"));
            n.children.push_back(readNode(child, kind));
        }
        return n;
    }
    Slot& s = n.slot;
    s.function = text(j, "function");
    s.mod = text(j, "mod");
    s.content = flag(j, "content");
    if (flag(j, "other")) s.other = kAny;
    else s.other = text(j, "other");
    if (s.function.empty() && s.mod.empty() && s.other.empty() && !s.content)
        throw std::runtime_error(say("布局中的每一项都要有 row、column、function、mod、other 或 content"));
    s.open = flag(j, "open") ? 1 : num(j, "open", 0);
    if (const auto it = j.find("input"); it != j.end() && it->is_object()) s.input = *it;
    s.image = text(j, "image");
    s.fit = text(j, "fit");
    s.together = text(j, "together");
    if (!s.together.empty() && s.together != "row" && s.together != "column" && s.together != "tabs")
        throw std::runtime_error(say("together 不能是 {}", s.together));
    return n;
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
    double size = side(const_cast<Size&>(n.size), direction);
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
    if (n.origin) only.origin = n.origin;  // 外层的大小优先
    if (n.folded > 0) only.folded = n.folded;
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

Arrangement::Slot* Arrangement::slotOf(const std::string& panel) {
    for (Slot* s : slots())
        if (std::ranges::find(s->panels, panel) != s->panels.end()) return s;
    return nullptr;
}

bool Arrangement::visible(const Node& n) {
    return n.kind == Kind::Slot ? n.slot.content || !n.slot.panels.empty() : std::ranges::any_of(n.children, visible);
}

bool Arrangement::hasRest(const Node& layer) {
    return std::ranges::any_of(layer.children, [&](const Node& c) { return visible(c) && extent(c, layer.kind) == 0; });
}

// ---- 摆放 ----

void Arrangement::place(const std::string& panel, const std::string& function, const std::string& mod,
                        const std::string& area, const Room& room) {
    // 指定了 mod 的位置优先于指定了功能的。有几个时用空着的
    const auto find = [&](auto&& matches) {
        Slot* found = nullptr;
        for (Slot* s : slots())
            if (!s->own && matches(*s) && (!found || (!found->panels.empty() && s->panels.empty()))) found = s;
        return found;
    };
    Slot* s = find([&](const Slot& x) { return !x.mod.empty() && x.mod == mod; });
    if (!s && !function.empty()) s = find([&](const Slot& x) { return x.mod.empty() && x.function == function; });
    if (s) return join(*s, panel, room);
    for (const std::string& where : {area, kAny, std::string("right")})
        for (Slot* other : slots())
            if (other->other == where) return put(*other, panel, function, mod);
    // layout 没有写明时，放在整个工作区的右边
    Node right;
    right.slot.other = kAny;
    right.size.width = kRestWidth;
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
    if (slot.now == "tabs") slot.sizes.clear();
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
    Slot* const s = slotOf(panel);
    if (!s) return;
    std::erase(s->panels, panel);
    s->sizes.erase(panel);
    if (s->panels.size() < 2) {
        s->now.clear();
        s->sizes.clear();
    }
    if (s->own && s->panels.empty()) {
        take(s);
        normalize(root_);
    }
}

// ---- 用户的调整 ----

bool Arrangement::resize(const std::vector<std::size_t>& path, const std::vector<double>& pixels, double gap) {
    Node tree = shown(root_);
    Node* layer = &tree;
    for (const std::size_t i : path) {
        if (i >= layer->children.size()) return false;
        layer = &layer->children[i];
    }
    const auto& parts = layer->children;
    if (parts.empty() || parts.size() != pixels.size() || std::ranges::any_of(pixels, [](double p) { return !(p > 0); }))
        return false;
    double whole = 0;
    for (std::size_t i = 0; i < parts.size(); ++i) whole += pixels[i] + (i + 1 == parts.size() ? 0 : gap > 0 ? gap : parts[i].line);
    // 第一个没有指定大小的，仍然占用其余的空间
    const auto rest = static_cast<std::size_t>(std::ranges::find_if(parts, [&](const Node& c) {
                          return extent(c, layer->kind) == 0;
                      }) - parts.begin());
    // 原来按像素的仍按像素，其余的按比例，窗口大小变化时跟着变。
    // 有按像素的时，窗口最多给它们 60%（见 docs/protocol.md），用户要的更多时都按比例
    const bool keep = rest == parts.size() || whole - pixels[rest] <= whole * 0.6;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i == rest || parts[i].folded > 0) continue;
        const bool pixel = keep && extent(parts[i], layer->kind) > 1;
        side(*parts[i].origin, layer->kind) = pixel ? std::max(2.0, pixels[i]) : std::min(1.0, pixels[i] / whole);
    }
    return true;
}

std::string Arrangement::fold(const Slot* slot, double width) {
    const std::function<bool(const Node&, bool)> holds = [&](const Node& n, bool content) {
        return n.kind == Kind::Slot ? (content ? n.slot.content : &n.slot == slot)
                                    : std::ranges::any_of(n.children, [&](const Node& c) { return holds(c, content); });
    };
    const auto one = [&](const Node& n) { return holds(n, false); };
    const auto main = [&](const Node& n) { return holds(n, true); };
    // 从外向里，直到它与主体分开的那一层
    Node* n = &root_;
    while (n->kind != Kind::Slot) {
        const auto at = std::ranges::find_if(n->children, one), content = std::ranges::find_if(n->children, main);
        if (at == n->children.end() || content == n->children.end()) return {};
        if (at == content) {
            n = &*at;
            continue;
        }
        if (n->kind != Kind::Row) return {};
        at->folded = width;
        return at < content ? "left" : "right";
    }
    return {};
}

// 取出一个位置，留下的空层由 normalize 去掉
Arrangement::Node Arrangement::take(const Slot* slot) {
    const auto [parent, index] = parentOf(slot);
    Node n = std::move(parent->children[index]);
    parent->children.erase(parent->children.begin() + static_cast<std::ptrdiff_t>(index));
    return n;
}

// 几个面板左右或上下排列时，拆成各自的位置，这样别的面板可以放到其中一个的旁边
void Arrangement::split(const Slot* slot) {
    const auto [parent, index] = parentOf(slot);
    Node& at = parent ? parent->children[index] : root_;
    std::vector<Node> parts;
    for (const std::string& panel : at.slot.panels) {
        Node one;
        if (parts.empty()) one.slot = at.slot;  // 第一个留在原来的位置，以后打开的仍放在这里
        else one.slot.own = true;
        one.slot.function = at.slot.function;
        one.slot.mod = at.slot.mod;
        one.slot.image = at.slot.image;
        one.slot.fit = at.slot.fit;
        one.slot.panels = {panel};
        one.slot.now.clear();
        one.slot.sizes.clear();
        if (const auto it = at.slot.sizes.find(panel); it != at.slot.sizes.end()) one.size = it->second;
        parts.push_back(std::move(one));
    }
    at = group(at.slot.now == "column" ? Kind::Column : Kind::Row, std::move(parts), at.size, at.line);
}

bool Arrangement::move(const std::string& panel, const std::string& to, const std::string& edge) {
    const bool center = edge == "center", before = edge == "left" || edge == "top";
    if (!center && !before && edge != "right" && edge != "bottom") return false;
    Slot* from = slotOf(panel);
    Slot* target = to.empty() ? nullptr : slotOf(to);
    if (!from || (!target && !to.empty())) return false;
    std::string beside = to;
    if (from == target) {
        // 拖到自己那一组标签页的边缘，是从中分出来；已经在一起的不必再合并
        if (from->now == "tabs" ? center : to == panel) return false;
        if (to == panel) beside = from->panels[from->panels.front() == panel];
    } else if (!target) {
        std::size_t shown = 0;
        for (const Slot* s : slots()) shown += s->panels.size();
        if (shown < 2) return false;
    }
    if (center && (!target || from->function != target->function || from->mod != target->mod)) return false;

    if (target && target->now != "tabs" && target->panels.size() > 1) {
        split(target);
        from = slotOf(panel);
    }
    Node moved;
    if (from->panels.size() > 1) {  // 几个中的一个，只影响这个工作区
        moved.slot.function = from->function;
        moved.slot.mod = from->mod;
        moved.slot.panels = {panel};
        moved.slot.own = true;
        remove(panel);
    } else {
        moved = take(from);
    }
    moved.size = {};
    moved.line = true;

    if (center) {
        Slot& s = *slotOf(beside);
        if (!moved.slot.own && s.own) {  // 以后打开的放在合并后的这一组里
            const std::vector<std::string> panels = s.panels;
            const std::string now = s.now;
            s = moved.slot;
            s.panels = panels;
            s.now = now;
        }
        s.panels.push_back(panel);
        s.now = "tabs";
        s.sizes.clear();
        normalize(root_);
        return true;
    }

    const Kind kind = edge == "left" || edge == "right" ? Kind::Row : Kind::Column;
    const auto pair = [&](Node rest, Size size, bool line) {
        rest.line = true;
        std::vector<Node> both;
        both.push_back(before ? moved : rest);
        both.push_back(before ? std::move(rest) : moved);
        return group(kind, std::move(both), size, line);
    };
    if (!target) {
        side(moved.size, kind) = 1.0 / 3;
        root_ = pair(std::move(root_), {}, true);
    } else {
        const auto [parent, index] = parentOf(slotOf(beside));
        Node& at = parent ? parent->children[index] : root_;
        if (parent && parent->kind == kind) {
            // 与它平分。它没有指定大小时，两个都分享其余的空间；这一层没有占用其余空间的时，由移来的占用
            if (hasRest(*parent)) side(moved.size, kind) = side(at.size, kind) /= 2;
            if (!before) std::swap(moved.line, at.line);
            parent->children.insert(parent->children.begin() + static_cast<std::ptrdiff_t>(index + !before), std::move(moved));
        } else {
            const Size size = std::exchange(at.size, {});
            const bool line = at.line;
            side(moved.size, kind) = 0.5;
            at = pair(at, size, line);
        }
    }
    normalize(root_);
    // 同一层中没有别的占用其余的空间时，由它占用
    const auto [parent, index] = parentOf(slotOf(panel));
    if (parent && parent->kind == kind && !hasRest(*parent)) side(parent->children[index].size, kind) = 0;
    return true;
}

// ---- 供窗口使用 ----

Arrangement::Node Arrangement::shown(Node& root) {
    Node n = expand(root);
    normalize(n);
    settle(n);
    return n;
}

Arrangement::Node Arrangement::expand(Node& n) {
    Node out;
    if (n.kind != Kind::Slot) {
        out = group(n.kind, {}, n.size, n.line);
        for (Node& c : n.children) out.children.push_back(expand(c));
    } else if (n.slot.content || n.slot.now == "tabs") {  // 几个标签页占同一个地方
        out = n;
    } else {
        out = group(n.slot.now == "column" ? Kind::Column : Kind::Row, {}, n.size, n.line);
        for (const std::string& panel : n.slot.panels) {
            Node one;
            one.slot.panels = {panel};
            one.slot.image = n.slot.image;
            one.slot.fit = n.slot.fit;
            one.origin = &n.slot.sizes[panel];
            one.size = *one.origin;
            out.children.push_back(std::move(one));
        }
    }
    out.origin = &n.size;
    if ((out.folded = n.folded) > 0) out.size.width = n.folded;
    return out;
}

// 占用其余空间的面板关闭后，由第一个按比例的代替，而不是大家一起放大，例如列表应当保持原来的宽度
void Arrangement::settle(Node& n) {
    for (Node& c : n.children) settle(c);
    if (std::ranges::any_of(n.children, [&](const Node& c) { return extent(c, n.kind) == 0; })) return;
    auto it = std::ranges::find_if(n.children, [&](const Node& c) { return extent(c, n.kind) <= 1; });
    // 收起的一列原来占用其余的空间时，由旁边的代替
    if (it == n.children.end() && std::ranges::any_of(n.children, [](const Node& c) { return c.folded > 0; }))
        it = std::ranges::find(n.children, 0, &Node::folded);
    if (it != n.children.end()) loosen(*it, n.kind);
}

void Arrangement::loosen(Node& n, Kind direction) {
    side(n.size, direction) = 0;
    if (n.kind != Kind::Slot && n.kind != direction)
        for (Node& c : n.children) loosen(c, direction);
}

Json Arrangement::describe() const {
    Node copy = root_;
    const Node n = shown(copy);
    return n.kind != Kind::Slot && n.children.empty() ? Json::object() : describe(n);
}

Json Arrangement::write(const Node& n, const std::function<Json(const Node&)>& slot) {
    Json j = Json::object();
    if (n.kind == Kind::Slot) {
        j = slot(n);
    } else {
        Json& children = j[n.kind == Kind::Row ? "row" : "column"] = Json::array();
        for (const Node& c : n.children) children.push_back(write(c, slot));
    }
    if (n.size.width > 0) j["width"] = n.size.width;
    if (n.size.height > 0) j["height"] = n.size.height;
    if (!n.line) j["line"] = false;
    if (n.folded > 0 && n.origin) j["fixed"] = true;  // 只有 shown 的结果写有 origin
    return j;
}

Json Arrangement::describe(const Node& n) {
    return write(n, [](const Node& one) -> Json {
        const auto& panels = one.slot.panels;
        Json j = one.slot.content ? Json{{"content", true}} : panels.size() > 1 ? Json{{"tabs", panels}} : Json{{"panel", panels.front()}};
        if (!one.slot.image.empty()) j["image"] = pictureOf(one.slot.image, one.slot.fit);
        return j;
    });
}

// ---- 图片 ----

Json withoutPictures(Json tree) {
    if (tree.is_object())
        for (const char* name : {"image", "fit"}) tree.erase(name);
    for (const char* layer : {"row", "column"})
        if (const auto it = tree.find(layer); it != tree.end())
            for (Json& child : *it) child = withoutPictures(std::move(child));
    return tree;
}

bool Arrangement::takePictures(Arrangement layout, const std::string& except) {
    bool changed = false;
    const auto from = layout.slots();
    for (Slot* s : slots()) {
        if (!except.empty() && std::ranges::contains(s->panels, except)) continue;
        // 依次是：同一个位置；同一个功能；layout 没有提到的，放在 other 中
        std::vector<const Slot*> same;
        const auto find = [&](const auto& fits) {
            if (same.empty()) std::ranges::copy_if(from, std::back_inserter(same), fits);
        };
        find([&](const Slot* one) { return one->function == s->function && one->mod == s->mod && one->other == s->other && one->content == s->content; });
        if (s->other.empty() && !s->content) {
            find([&](const Slot* one) { return !s->function.empty() && one->function == s->function; });
            find([](const Slot* one) { return !one->other.empty(); });
        }
        if (same.empty() || std::ranges::any_of(same, [&](const Slot* one) { return one->image == s->image && one->fit == s->fit; })) continue;
        s->image = same.front()->image;
        s->fit = same.front()->fit;
        changed = true;
    }
    return changed;
}

// ---- 供保存 ----

void Arrangement::clean(Node& n) {
    std::erase_if(n.children, [](const Node& c) { return c.slot.own; });
    for (Node& c : n.children) clean(c);
}

Json Arrangement::describeSlot(const Slot& s) {
    Json j = Json::object();
    if (!s.function.empty()) j["function"] = s.function;
    if (!s.mod.empty()) j["mod"] = s.mod;
    if (s.other == kAny) j["other"] = true;
    else if (!s.other.empty()) j["other"] = s.other;
    if (s.content) j["content"] = true;
    if (s.open > 0) j["open"] = s.open;
    if (!s.input.empty()) j["input"] = s.input;
    if (!s.together.empty()) j["together"] = s.together;
    if (!s.image.empty()) j["image"] = s.image;
    if (!s.fit.empty()) j["fit"] = s.fit;
    return j;
}

Json Arrangement::save() const {
    Node n = root_;
    clean(n);
    normalize(n);
    return write(n, [](const Node& one) { return describeSlot(one.slot); });
}

Json Arrangement::whole() const {
    return write(root_, [](const Node& one) {
        const Slot& s = one.slot;
        Json j = describeSlot(s);
        if (s.panels.empty()) return j;
        j["panels"] = s.panels;
        if (s.own) j["own"] = true;
        if (!s.now.empty()) j["now"] = s.now;
        for (const auto& [panel, size] : s.sizes) j["sizes"][panel] = {size.width, size.height};
        return j;
    });
}

Arrangement Arrangement::fromWhole(const Json& whole) {
    Arrangement a;
    a.root_ = readNode(whole, Kind::Slot);
    fill(a.root_, whole);
    return a;
}

void Arrangement::fill(Node& n, const Json& j) {
    if (n.kind != Kind::Slot) {
        const Json& children = j.at(n.kind == Kind::Row ? "row" : "column");
        for (std::size_t i = 0; i < n.children.size(); ++i) fill(n.children[i], children.at(i));
        return;
    }
    Slot& s = n.slot;
    if (!j.contains("panels")) return;
    s.panels = j["panels"].get<std::vector<std::string>>();
    s.own = flag(j, "own");
    s.now = text(j, "now");
    if (j.contains("sizes"))
        for (const auto& [panel, size] : j["sizes"].items()) s.sizes[panel] = {size.at(0).get<double>(), size.at(1).get<double>()};
}

void Arrangement::keep(const Arrangement& old, bool sizes) {
    Arrangement before = old;
    for (Slot* s : slots()) {
        if (s->panels.size() < 2) continue;
        const Slot* o = before.slotOf(s->panels.front());
        if (!o || o->panels != s->panels) continue;
        s->now = o->now;
        if (sizes) s->sizes = o->sizes;
    }
}

}  // namespace cerdr
