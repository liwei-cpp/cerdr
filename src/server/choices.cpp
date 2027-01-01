#include "server/choices.h"

#include <algorithm>
#include <filesystem>
#include <set>

#include "common/say.h"
#include "server/interface_version.h"

namespace cerdr {
namespace {
constexpr const char* kBar = "panel.bar";
constexpr std::size_t kRecent = 3;  // 工具栏上最近使用的 mod 的个数
constexpr std::size_t kChosen = 8;  // 每个功能记住几个选过的 mod
constexpr std::size_t kShapes = 8;  // 每个 layout 记住几种摆法的调整
constexpr double kFolded = 48;      // 列表所在的一列收起以后有多宽
}

// ---- 由哪个 mod 提供功能 ----

const Choices::Failure* Choices::failure(const std::string& mod) const {
    const Mod* m = data_.mod(mod);
    const auto it = failures_.find(mod);
    return m && it != failures_.end() && it->second.revision == m->revision ? &it->second : nullptr;
}

bool Choices::usable(const std::string& mod) const {
    const Failure* f = failure(mod);
    return data_.mod(mod) && (!f || f->kept);
}

std::vector<const Mod*> Choices::providers(const std::string& function) const {
    std::vector<const Mod*> found;
    for (const Mod& m : data_.mods)
        if (m.canProvide(function)) found.push_back(&m);
    // data_.mods 已经按安装顺序排列，自带的在最后
    const auto last = chosen_.find(function);
    const std::string fixed = pinned(function);
    const auto rank = [&](const Mod* m) {
        if (!usable(m->id)) return std::pair(3, std::ptrdiff_t{0});
        if (m->id == fixed) return std::pair(0, std::ptrdiff_t{-1});
        if (last != chosen_.end())
            if (const auto it = std::ranges::find(last->second, m->id); it != last->second.end())
                return std::pair(0, it - last->second.begin());
        return std::pair(elsewhere(*m) ? 2 : 1, std::ptrdiff_t{0});
    };
    std::ranges::stable_sort(found, {}, rank);
    return found;
}

void Choices::markChosen(const std::string& function, const std::string& mod) {
    auto& list = chosen_[function];
    std::erase(list, mod);
    list.insert(list.begin(), mod);
    if (list.size() > kChosen) list.resize(kChosen);
}

void Choices::pin(const std::string& function, const std::string& mod) {
    if (mod.empty())
        pinned_.erase(function);
    else
        pinned_[function] = mod;
}

std::string Choices::pinned(const std::string& function) const {
    const auto it = pinned_.find(function);
    return it != pinned_.end() ? it->second : "";
}

const Mod* Choices::choose(const std::string& function, const std::string& mod) const {
    if (!mod.empty()) {
        const Mod* m = data_.mod(mod);
        return m && (function.empty() || m->canProvide(function)) ? m : nullptr;
    }
    const auto found = providers(function);
    return found.empty() ? nullptr : found.front();
}

const Mod* Choices::instead(const std::string& function, const std::string& mod) const {
    for (const Mod* m : providers(function))
        if (m->id != mod && usable(m->id)) return m;
    return nullptr;
}

// 指定的 mod 不能用时，按功能另选一个
const Mod* Choices::chosen(const Json& entry) const {
    const std::string function = text(entry, "function"), mod = text(entry, "mod");
    const Mod* m = mod.empty() ? nullptr : choose(function, mod);
    return function.empty() || (m && usable(mod)) ? m : choose(function);
}

void Choices::markFailed(const std::string& mod, const std::string& revision, const std::string& message, bool kept) {
    failures_[mod] = {revision, message, kept};
}

std::string Choices::problem(const std::string& mod) const {
    const Failure* f = failure(mod);
    return f && !f->kept ? f->message : "";
}

std::vector<std::string> Choices::problems() const {
    std::vector<std::string> out;
    for (const auto& [mod, _] : failures_)
        if (const Failure* f = failure(mod)) out.push_back(f->message);
    // 安全模式或者 mod.json 有错误时，它仍算作已经安装
    for (const auto& [function, mod] : pinned_) {
        const auto f = data_.functions.find(function);
        if (f == data_.functions.end() || data_.mod(mod) || std::ranges::count(data_.installed, mod)) continue;
        out.push_back(say("固定用于“{}”的 {} 已经卸载，暂时改用别的", text(f->second, "title"), mod));
    }
    return out;
}

// ---- 显示在哪里 ----

Json Choices::source(const std::string& part) const {
    return {{part, withoutPictures(data_.layout.at(part))}};
}

Arrangement Choices::original(const std::string& part) const {
    return Arrangement::read(data_.layout.at(part));
}

const Json* Choices::adjustment(const std::string& part) const {
    const auto layout = adjusted_.find(data_.layoutId);
    if (data_.layoutId.empty() || layout == adjusted_.end()) return nullptr;
    const auto it = layout->second.find(part);
    if (it == layout->second.end()) return nullptr;
    const auto one = std::ranges::find(it->second, source(part), &Adjustment::from);
    return one != it->second.end() ? &one->tree : nullptr;
}

Json Choices::basis() const {
    const Json* tree = adjustment("workspace");
    return {origin(), tree ? *tree : Json()};
}

Arrangement Choices::arrangement(const std::string& part) const {
    const Json* tree = adjustment(part);
    if (!tree) return original(part);
    Arrangement a = Arrangement::read(*tree);
    a.takePictures(original(part));
    return a;
}

void Choices::adjust(const std::string& part, const Arrangement& a) {
    if (data_.layoutId.empty()) return;
    const Json tree = withoutPictures(a.save());
    auto& all = adjusted_[data_.layoutId][part];
    std::erase_if(all, [now = source(part)](const Adjustment& one) { return one.from == now; });
    if (tree == withoutPictures(original(part).save())) return;
    all.push_back({source(part), tree});
    if (all.size() > kShapes) all.erase(all.begin());
}

void Choices::restore(const std::string& layout) {
    if (layout != data_.layoutId) return void(adjusted_.erase(layout));
    for (auto& [part, all] : adjusted_[layout])  // 别的摆法的留着
        std::erase_if(all, [now = source(part)](const Adjustment& one) { return one.from == now; });
}

Arrangement Choices::window(Json& panels, std::string& side) const {
    Arrangement a = arrangement("window");
    panels = Json::array();
    const Arrangement::Slot* list = nullptr;
    for (Arrangement::Slot* s : a.slots()) {
        if (s->content || !s->other.empty()) continue;
        s->panels = {std::to_string(panels.size())};
        const Mod* m = chosen({{"function", s->function}, {"mod", s->mod}});
        if (!list && m && std::ranges::contains(m->provides, "workspace.list")) list = s;
        // 没有安装的也写出名称，窗口据此说明缺少哪个
        const std::string missing = data_.mod(s->mod) ? "" : s->mod;
        panels.push_back({{"function", s->function}, {"mod", m ? m->id : missing}, {"input", s->input}});
    }
    side = list ? a.fold(list, folded_ ? kFolded : 0) : "";
    return a;
}

Json Choices::window() const {
    Json panels;
    std::string side;
    const Arrangement a = window(panels, side);
    return {{"panels", panels}, {"tree", a.describe()}, {"side", side}};
}

bool Choices::resizeWindow(const std::vector<std::size_t>& path, const std::vector<double>& pixels) {
    Json panels;
    std::string side;
    Arrangement a = window(panels, side);
    if (!a.resize(path, pixels, gap())) return false;
    adjust("window", a);
    return true;
}

double Choices::gap() const {
    return num(data_.theme, "gap", 0);
}

Json Choices::backdrop(const std::string& part) const {
    const Json& tree = data_.layout.at(part);
    const std::string image = text(tree, "image");
    return image.empty() ? Json::object() : pictureOf(image, text(tree, "fit"));
}

Json Choices::layout() const {
    Json toolbar = data_.layout.value("toolbar", Json::array());
    for (Json& e : toolbar)  // 图标相对于原来的 layout 文件
        if (const std::string icon = text(e, "icon"); !icon.empty()) e["icon"] = data_.besideLayout(icon);
    Json all = {{"cerdr", interfaceName()}, {"window", arrangement("window").save()}, {"workspace", arrangement("workspace").save()}, {"toolbar", toolbar}};
    for (const char* part : {"window", "workspace"})
        for (const char* name : {"image", "fit"})  // 最外层的不在切分树的规则中
            if (const auto it = data_.layout[part].find(name); it != data_.layout[part].end()) all[part][name] = *it;
    if (const auto it = data_.layout.find("panel"); it != data_.layout.end()) {
        all["panel"] = *it;
        for (Json& e : all["panel"])  // 与图标相同
            if (const std::string effect = text(e, "effect"); !effect.empty()) e["effect"] = data_.besideLayout(effect);
    }
    if (!data_.layoutStyles.empty()) all["styles"] = data_.layoutStyles;
    for (const char* same : {"theme", "mods"})
        if (const auto it = data_.layout.find(same); it != data_.layout.end()) all[same] = *it;
    if (const auto it = data_.layout.find("sounds"); it != data_.layout.end()) {
        all["sounds"] = *it;
        if (it->is_object())
            for (Json& sound : all["sounds"])  // 与图标相同
                if (sound.is_string()) sound = data_.besideLayout(sound.get<std::string>());
    }
    return all;
}

// ---- 缺少的 mod ----

const LayoutInfo* Choices::current() const {
    const auto it = std::ranges::find(data_.layouts, data_.layoutId, &LayoutInfo::id);
    return it != data_.layouts.end() ? &*it : nullptr;
}

bool Choices::elsewhere(const Mod& mod) const {
    const LayoutInfo* now = current();
    const auto uses = [&](const LayoutInfo& l) { return std::ranges::contains(l.installed, mod.id); };
    return !mod.inWorkspace() && !(now && uses(*now)) && std::ranges::any_of(data_.layouts, uses);
}

bool Choices::asks() const {
    const LayoutInfo* now = current();
    const auto known = asked_.find(data_.layoutId);
    return now && std::ranges::any_of(now->missing, [&](const auto& m) {
        return known == asked_.end() || !std::ranges::count(known->second, m.mod);
    });
}

void Choices::markAsked() {
    if (const LayoutInfo* now = current())
        for (const auto& m : now->missing)
            if (auto& known = asked_[now->id]; !std::ranges::count(known, m.mod)) known.push_back(m.mod);
}

bool Choices::noteInstalled() {
    bool changed = false;
    if (const LayoutInfo* now = current())
        for (const std::string& mod : now->installed)
            if (auto& known = asked_[now->id]; !std::ranges::count(known, mod)) known.push_back(mod), changed = true;
    return changed;
}

// ---- 每个面板上的内容 ----

// layout 没有指定，或者指定的不能用时，按功能选择，保证总有标题栏
const Mod* Choices::bar() const {
    if (const auto it = data_.layout.find("panel"); it != data_.layout.end())
        for (const Json& e : *it)
            if (const Mod* m = chosen(e); m && m->onPanel() && m->canProvide(kBar) && usable(m->id)) return m;
    return choose(kBar);
}

std::vector<std::string> Choices::effects() const {
    std::vector<std::string> out;
    for (const Mod& m : data_.mods)
        if (m.isEffect() && usable(m.id)) out.push_back(m.id);
    return out;
}

const Mod* Choices::instead(const LayoutInfo::Missing::Place& place) const {
    if (place.part == "panel") return choose(kBar);
    if (place.part == "workspace" || place.function.empty()) return nullptr;  // 工作区里只是跳过这个位置
    return choose(place.function);
}

// ---- 工具栏 ----

bool Choices::confirms(const std::string& function) const {
    const auto it = data_.functions.find(function);
    return it != data_.functions.end() && flag(it->second, "confirm");
}

bool Choices::openable(const Mod& mod) const {
    if (mod.onPanel() || mod.isEffect() || !mod.hasInterface()) return false;
    if (!mod.provides.empty() && std::ranges::all_of(mod.provides, [&](const auto& f) { return confirms(f); })) return false;
    return std::ranges::none_of(data_.mods, [&](const Mod& frame) {
        return frame.bundled && !frame.inWorkspace() &&
               std::ranges::any_of(frame.provides, [&](const auto& f) { return mod.canProvide(f); });
    });
}

// data_.mods 已经按这个次序：用户安装的在前，先安装的在前
Json Choices::languages() const {
    Json out = Json::array();
    std::set<std::string> taken;
    for (const Mod& m : data_.mods)
        for (Json l : m.languages) {
            Json own = Json::array();
            for (const Json& e : l["extensions"]) {
                std::string name = e.get<std::string>();
                std::ranges::transform(name, name.begin(), [](unsigned char c) { return std::tolower(c); });
                if (taken.insert(name).second) own.push_back(name);
            }
            if (own.empty()) continue;
            l["extensions"] = std::move(own);
            l["mod"] = m.id;
            out.push_back(std::move(l));
        }
    return out;
}

bool Choices::hasButton(const Mod& mod) const {
    const auto it = data_.layout.find("toolbar");
    if (it == data_.layout.end()) return false;
    if (std::ranges::any_of(*it, [&](const Json& e) { return chosen(e) == &mod; })) return true;
    return !mod.provides.empty() && std::ranges::all_of(mod.provides, [&](const auto& f) {
        return std::ranges::any_of(*it, [&](const Json& e) { return text(e, "function") == f; });
    });
}

// 先是 layout 指定的，然后是最近使用的
Json Choices::toolbar() const {
    Json buttons = Json::array();
    std::set<std::string> shown;
    if (const auto it = data_.layout.find("toolbar"); it != data_.layout.end())
        for (const Json& e : *it) {
            const Mod* m = chosen(e);
            if (!m || !shown.insert(m->id).second) continue;
            const std::string icon = data_.styles.at(m->id).ownIcon ? "" : text(e, "icon");  // 用户自己选的优先
            buttons.push_back({{"mod", m->id}, {"function", text(e, "function")},
                               {"icon", icon.empty() ? "" : data_.besideLayout(icon)}});
        }
    for (const Recent& r : recent_)
        if (const Mod* m = data_.mod(r.mod); m && openable(*m) && !hasButton(*m) && shown.insert(m->id).second)
            buttons.push_back({{"mod", m->id}, {"function", ""}, {"icon", ""}});
    return buttons;
}

void Choices::markUsed(const std::string& id) {
    const Mod* m = data_.mod(id);
    if (!m || !openable(*m) || hasButton(*m)) return;
    int last = 0;
    for (const Recent& r : recent_) last = std::max(last, r.used);
    auto place = std::ranges::find(recent_, id, &Recent::mod);
    if (place == recent_.end() && recent_.size() < kRecent) place = recent_.insert(recent_.end(), Recent{});
    // 不显示的最先让出位置
    if (place == recent_.end())
        place = std::ranges::min_element(recent_, {}, [&](const Recent& r) {
            const Mod* old = data_.mod(r.mod);
            return old && !hasButton(*old) ? r.used : -1;
        });
    *place = {id, last + 1};
}

// ---- 保存 ----

void Choices::load(const Json& state) {
    folded_ = flag(state, "folded");
    for (const Json& r : state.value("recent", Json::array()))
        if (r.is_object()) recent_.push_back({text(r, "mod"), num(r, "used", 0)});
    const Json chosen = state.value("chosen", Json::object()), pinned = state.value("pinned", Json::object()),
               asked = state.value("asked", Json::object()), layouts = state.value("layouts", Json::object());
    for (const auto& [function, mods] : chosen.items())
        for (const Json& m : mods)
            if (m.is_string()) chosen_[function].push_back(m);
    for (const auto& [function, mod] : pinned.items())
        if (mod.is_string()) pinned_[function] = mod;
    for (const auto& [layout, mods] : asked.items())
        for (const Json& m : mods)
            if (m.is_string()) asked_[layout].push_back(m);
    for (const auto& [layout, parts] : layouts.items())
        for (const auto& [part, written] : parts.items())
            for (const Json& a : written.is_array() ? written : Json::array({written})) {  // 以前只记一种，不是数组
                try {
                    Arrangement::read(a.at("tree"));
                    adjusted_[layout][part].push_back({{{part, withoutPictures(a.at("from").at(part))}}, withoutPictures(a.at("tree"))});
                } catch (const std::exception&) {  // 内容损坏时，用 layout 写的
                }
            }
}

void Choices::save(Json& state) const {
    state["recent"] = Json::array();
    for (const Recent& r : recent_) state["recent"].push_back({{"mod", r.mod}, {"used", r.used}});
    state["chosen"] = chosen_;
    state["pinned"] = pinned_;
    state["asked"] = asked_;
    state["folded"] = folded_;
    for (const auto& [layout, parts] : adjusted_)
        for (const auto& [part, all] : parts)
            for (const Adjustment& a : all) state["layouts"][layout][part].push_back({{"from", a.from}, {"tree", a.tree}});
}

}  // namespace cerdr
