#include "server/choices.h"

#include <algorithm>
#include <filesystem>
#include <set>

namespace fs = std::filesystem;

namespace cerdr {
namespace {
constexpr std::size_t kRecent = 3;  // 工具栏上最近使用的 mod 的个数
constexpr std::size_t kChosen = 8;  // 每个功能记住几个选过的 mod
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
        if (!usable(m->id)) return std::pair(2, std::ptrdiff_t{0});
        if (m->id == fixed) return std::pair(0, std::ptrdiff_t{-1});
        if (last == chosen_.end()) return std::pair(1, std::ptrdiff_t{0});
        const auto it = std::ranges::find(last->second, m->id);
        return std::pair(it != last->second.end() ? 0 : 1, it != last->second.end() ? it - last->second.begin() : 0);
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

std::vector<std::string> Choices::problems() const {
    std::vector<std::string> out;
    for (const auto& [mod, _] : failures_)
        if (const Failure* f = failure(mod)) out.push_back(f->message);
    // 安全模式或者 mod.json 有错误时，它仍算作已经安装
    for (const auto& [function, mod] : pinned_) {
        const auto f = data_.functions.find(function);
        if (f == data_.functions.end() || data_.mod(mod) || std::ranges::count(data_.installed, mod)) continue;
        out.push_back("固定用于“" + text(f->second, "title") + "”的 " + mod + " 已经卸载，暂时改用别的");
    }
    return out;
}

// ---- 显示在哪里 ----

Arrangement Choices::arrangement(const char* part, bool frame) const {
    const auto get = [&](const char* key) {
        const auto it = data_.layout.find(key);
        return it != data_.layout.end() ? *it : Json::array();
    };
    const Json tree = get(part);
    if (tree.is_object()) return Arrangement::read(tree);
    return Arrangement::fromAreas(tree, get("placements"), frame, [this](const Json& entry) {
        const Mod* m = chosen(entry);
        return m ? m->placement : "";
    });
}

Arrangement Choices::arrangement() const { return arrangement("workspace", false); }

Json Choices::window() const {
    Arrangement a = arrangement("window", true);
    Json panels = Json::array();
    for (Arrangement::Slot* s : a.slots()) {
        if (s->content || !s->other.empty()) continue;
        s->panels = {std::to_string(panels.size())};
        const Mod* m = chosen({{"function", s->function}, {"mod", s->mod}});
        panels.push_back({{"function", s->function}, {"mod", m ? m->id : ""}, {"input", s->input}});
    }
    return {{"panels", panels}, {"tree", a.describe()}};
}

// ---- 工具栏 ----

bool Choices::openable(const Mod& mod) const {
    if (mod.background) return false;
    return std::ranges::none_of(data_.mods, [&](const Mod& frame) {
        return frame.bundled && !frame.inWorkspace() &&
               std::ranges::any_of(frame.provides, [&](const auto& f) { return mod.canProvide(f); });
    });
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
            const std::string icon = text(e, "icon");
            buttons.push_back({{"mod", m->id}, {"function", text(e, "function")},
                               {"icon", icon.empty() ? "" : (fs::path(data_.layoutDir) / icon).string()}});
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
    for (const Json& r : state.value("recent", Json::array()))
        if (r.is_object()) recent_.push_back({text(r, "mod"), num(r, "used", 0)});
    for (const auto& [function, mods] : state.value("chosen", Json::object()).items())
        for (const Json& m : mods)
            if (m.is_string()) chosen_[function].push_back(m);
    for (const auto& [function, mod] : state.value("pinned", Json::object()).items())
        if (mod.is_string()) pinned_[function] = mod;
}

void Choices::save(Json& state) const {
    state["recent"] = Json::array();
    for (const Recent& r : recent_) state["recent"].push_back({{"mod", r.mod}, {"used", r.used}});
    state["chosen"] = chosen_;
    state["pinned"] = pinned_;
}

}  // namespace cerdr
