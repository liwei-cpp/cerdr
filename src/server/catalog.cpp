#include "server/catalog.h"

#include "common/language.h"
#include "common/paths.h"
#include "common/say.h"
#include "server/background.h"
#include "server/catalog_files.h"
#include "server/config_fields.h"
#include "server/layout_files.h"
#include "server/layout_options.h"
#include "server/status.h"
#include "server/text_file.h"

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <utility>

namespace fs = std::filesystem;

namespace cerdr {
namespace {
constexpr std::uint64_t kSettleMs = 120;  // 保存文件常分成几步，等停止变化后再读取
constexpr std::uint64_t kLookMs = 3000;   // 不能监视时，隔这么久自己读取一次
}

Catalog::Catalog(uv_loop_t* loop, Hub& hub, CatalogDirs dirs, std::string stateFile)
    : loop_(loop), hub_(hub), dirs_(std::move(dirs)), stateFile_(std::move(stateFile)) {
    delay_.reset(new uv_timer_t);
    uv_timer_init(loop_, delay_.get());
    delay_->data = this;

    // 预先建立目录，用户放入文件后就能发现
    std::error_code ec;
    for (const char* d : {"mods", "functions", "layouts", "themes", "styles"}) fs::create_directories(fs::path(dirs_.config) / d, ec);
    if (std::ifstream in(stateFile_); in)
        if (const Json j = Json::parse(in, nullptr, false); j.is_object()) {
            for (const Json& id : j.value("installed", Json::array()))
                if (id.is_string()) data_.installed.push_back(id.get<std::string>());
            choices_.load(j);
        }
    apply(readCatalog(dirs_, data_, safe_));

    hub.onLocalRequest("catalog.get", [this](const Request& r) {
        // 语言与窗口的相同：窗口打开时决定，之后不变。同时打开几个时，由最近打开的决定
        const bool changed = useLanguage(text(r.params, "language"));
        if (r.params.contains("safe")) setSafe(flag(r.params, "safe"));
        if (!changed) return r.ok(describe());
        refresh([this, r] { r.ok(describe()); });
    });
    // 由连接过来的机器告诉这里，它的窗口用哪种语言
    hub.onRequest("interface.language", [this](const Request& r) {
        if (!useLanguage(text(r.params, "language"))) return r.ok();
        refresh([r] { r.ok(); });
    });
    hub.onLocalRequest("mod.used", [this](const Request& r) {
        const Json before = describe();
        const std::string function = text(r.params, "function"), mod = text(r.params, "mod");
        if (function.empty())
            choices_.markUsed(mod);
        else
            choices_.markChosen(function, mod);
        saveState();
        announce(before);
        r.ok();
    });
    hub.onLocalRequest("function.pin", [this](const Request& r) {
        const Json before = describe();
        const std::string function = text(r.params, "function"), mod = text(r.params, "mod");
        if (!mod.empty()) choose(function, mod);  // 检查能否提供
        choices_.pin(function, mod);
        saveState();
        announce(before);
        r.ok();
    });
    hub.onLocalRequest("mod.failed", [this](const Request& r) { failed(r); });
    hub.onLocalRequest("mod.retry", [this](const Request& r) {
        const Json before = describe();
        choices_.forgetFailure(text(r.params, "mod"));
        announce(before);
        r.ok();
    });
    hub.onLocalRequest("layout.resize", [this](const Request& r) {
        const Json before = describe();
        if (!choices_.resizeWindow(r.params.at("path").get<std::vector<std::size_t>>(),
                                   r.params.at("sizes").get<std::vector<double>>()))
            throw RequestError("bad_request", say("布局刚刚变化，没有调整大小"));
        saveState();
        announce(before);
        r.ok();
    });
    hub.onLocalRequest("layout.fold", [this](const Request& r) {
        const Json before = describe();
        choices_.fold(flag(r.params, "folded"));
        saveState();
        announce(before);
        r.ok();
    });
    hub.onLocalRequest("layout.use", [this](const Request& r) { useLayout(r); });
    hub.onLocalRequest("layout.set", [this](const Request& r) { setOption(r); });
    hub.onLocalRequest("layout.reset", [this](const Request& r) {
        if (safe_) throw RequestError("bad_request", say("安全模式下不能改变 layout 的参数"));
        writeFile(r, [dirs = dirs_, layout = data_.layoutId] { return forgetOptions(dirs, layout); });
    });
    hub.onLocalRequest("layout.save", [this](const Request& r) { saveLayout(r); });
    hub.onLocalRequest("settings.set", [this](const Request& r) { setSetting(r); });
    hub.onLocalRequest("layout.asked", [this](const Request& r) {
        const Json before = describe();
        choices_.markAsked();
        saveState();
        announce(before);
        r.ok();
    });
}

const Mod& Catalog::choose(const std::string& function, const std::string& mod) const {
    if (const Mod* m = choices_.choose(function, mod)) return *m;
    if (mod.empty()) throw RequestError("no_provider", say("还没有安装能提供 {} 的 mod", function));
    if (!data_.mod(mod)) throw RequestError("no_mod", say("没有安装 {}", mod));
    throw RequestError("no_provider", say("{} 不提供 {}", mod, function));
}

// 窗口打不开一个 mod
void Catalog::failed(const Request& r) {
    const Json before = describe();
    const std::string mod = text(r.params, "mod");
    const bool kept = flag(r.params, "kept");
    choices_.markFailed(mod, text(r.params, "revision"), text(r.params, "message"), kept);
    announce(before);
    const Mod* other = kept ? nullptr : choices_.instead(text(r.params, "function"), mod);
    r.ok({{"mod", other ? other->id : ""}});
}

void Catalog::adjust(const Arrangement& workspace) {
    const Json before = describe();
    choices_.adjust(workspace);
    saveState();
    announce(before);
}

void Catalog::restoreLayout() {
    const Json before = describe();
    choices_.restore(data_.layoutId);
    saveState();
    announce(before);
}

// 改用另一个 layout。安全模式下也可以，正常打开时才生效：可能就是因为现在的不能用
void Catalog::useLayout(const Request& r) {
    const std::string id = text(r.params, "name");
    const auto l = std::ranges::find(data_.layouts, id, &LayoutInfo::id);
    if (l == data_.layouts.end()) throw RequestError("bad_request", say("没有名为 {} 的 layout", id));
    if (!l->problem.empty()) throw RequestError("bad_request", say("不能使用“{}”：{}", l->title, l->problem));
    if (id == data_.layoutId && text(data_.settings, "layout", "main") == id) return r.ok();
    writeSetting(r, "layout", id);
}

// 有变化时返回 true，之后要重新读取
bool Catalog::useLanguage(const std::string& language) {
    if (language == dirs_.language || !isLanguage(language)) return false;
    dirs_.language = language;
    setLanguage(language);
    return true;
}

// 用户在设置窗口里选的。只能改有固定几种选择的，别的要写内容，由用户修改文件
void Catalog::setSetting(const Request& r) {
    const std::string name = text(r.params, "name");
    const Json value = r.params.value("value", Json()), now = data_.settings.value(name, Json());
    std::vector<std::string> problems;
    if (name != "language" && name != "focus" && name != "sounds") throw RequestError("bad_request", say("不能这样修改设置 {}", name));
    if (!value.is_null()) knownFields(ConfigFile::Settings, {{name, value}}, problems);
    if (!problems.empty()) throw RequestError("bad_request", problems.front());
    if (name == "language" && value.is_string() && !isLanguage(value.get<std::string>()))
        throw RequestError("bad_request", say("{} 不是语言的编号，应写作 en 这样", value.get<std::string>()));
    // 不能丢掉用户写好的内容
    if (value.is_structured() || now.is_structured())
        throw RequestError("bad_request", say("settings.json 中的 {} 写的是具体内容，请直接修改这个文件", name));
    if (value == now) return r.ok();
    writeSetting(r, name, value);
}

void Catalog::writeSetting(const Request& r, const std::string& name, const Json& value) {
    writeFile(r, [dirs = dirs_, name, value] { return changeSetting(dirs, name, value); });
}

void Catalog::writeFile(const Request& r, std::function<std::string()> write, Json ok) {
    auto error = std::make_shared<std::string>();
    inBackground(
        loop_, [error, write = std::move(write)] { *error = write(); },
        [this, r, error, ok = std::move(ok)] {
            if (!error->empty()) return r.fail("bad_request", *error);
            refresh([r, ok] { r.ok(ok); });  // 不等发现文件的变化，生效以后才应答
        });
}

// 用户为正在使用的 layout 选了一个参数的值，没有写时换成下一个
void Catalog::setOption(const Request& r) {
    if (safe_) throw RequestError("bad_request", say("安全模式下不能改变 layout 的参数"));
    const std::string name = text(r.params, "name");
    const auto o = std::ranges::find_if(data_.layoutOptions, [&](const Json& one) { return one["id"] == name; });
    if (o == data_.layoutOptions.end()) throw RequestError("bad_request", say("正在使用的 layout 没有参数 {}", name));
    Json value;
    try {
        value = optionValue(name, *o, r.params.value("value", Json()), (*o)["value"]);
    } catch (const std::exception& e) {
        throw RequestError("bad_request", e.what());
    }
    if (value == (*o)["value"]) return r.ok({{"value", value}});
    const Json kept = value == (*o)["default"] ? Json() : value;
    writeFile(r, [dirs = dirs_, layout = data_.layoutId, name, kept] { return changeOption(dirs, layout, name, kept); }, {{"value", value}});
}

// 把现在的摆放保存为新的 layout，并改用它。原来的恢复成文件中写的样子
void Catalog::saveLayout(const Request& r) {
    if (safe_) throw RequestError("bad_request", say("安全模式下不能保存 layout"));
    std::string id = cleanText(text(r.params, "name"), 60);
    id.erase(0, id.find_first_not_of(' '));
    id.erase(id.find_last_not_of(' ') + 1);
    if (id.empty() || id.starts_with('.') || id.find_first_of("/\\:*?\"<>|") != std::string::npos)
        throw RequestError("bad_request", say("名称不能为空，不能以点开头，也不能含有 / \\ : * ? \" < > |"));
    auto error = std::make_shared<std::string>();
    inBackground(
        loop_, [error, dirs = dirs_, id, layout = choices_.layout()] { *error = writeLayout(dirs, id, layout); },
        [this, r, error, id, old = data_.layoutId] {
            if (!error->empty()) return r.fail("bad_request", *error);
            choices_.restore(old);
            saveState();
            reload();
            r.ok({{"layout", id}});
        });
}

Json Catalog::describe() const {
    Json mods = Json::array(), functions = Json::array(), layout = data_.layout, problems = choices_.problems();
    const auto earlier = [](const ModStyle& s) {
        Json all = Json::array();
        for (const auto& e : s.earlier) all.push_back({{"version", e.version}, {"icon", e.icon}});
        return all;
    };
    for (const Mod& m : data_.mods) {
        const ModStyle& s = data_.styles.at(m.id);
        const bool openable = choices_.openable(m);
        mods.push_back({{"id", m.id}, {"title", m.title}, {"description", m.description}, {"icon", s.icon}, {"iconRevision", s.iconRevision},
                        {"options", s.options}, {"parts", s.looks},
                        {"adjustable", !m.isEffect() && (openable || !m.options.empty() || !m.parts.empty())}, {"style", s.from},
                        {"earlier", earlier(s)}, {"main", m.main}, {"dir", m.dir},
                        {"revision", m.revision}, {"scope", m.scope}, {"provides", m.provides},
                        {"multiple", m.multiple}, {"bundled", m.bundled},
                        {"openable", openable}, {"problem", choices_.problem(m.id)},
                        {"plugin", m.plugin}, {"pluginRevision", m.pluginRevision}, {"texts", m.texts}});
    }
    for (const auto& [id, definition] : data_.functions) {
        Json f = definition;
        f["providers"] = Json::array();
        for (const Mod* p : choices_.providers(id)) f["providers"].push_back(p->id);
        f["pinned"] = choices_.pinned(id);
        functions.push_back(std::move(f));
    }
    layout["window"] = choices_.window();
    const Mod* bar = choices_.bar();
    layout["bar"] = bar ? bar->id : "";
    layout["effects"] = choices_.effects();
    layout["images"] = {{"window", choices_.backdrop("window")}, {"workspace", choices_.backdrop("workspace")}};
    layout["revision"] = data_.layoutRevision;
    layout["id"] = data_.layoutId;
    layout["options"] = safe_ ? Json::array() : data_.layoutOptions;
    layout["unused"] = Json::array();  // 写了样式，但是没有安装的 mod
    for (const auto& [id, style] : data_.layoutStyles.items())
        if (!data_.styled(id)) layout["unused"].push_back(id);
    layout["adjusted"] = choices_.adjusted();
    layout["folded"] = choices_.folded();
    layout["asks"] = choices_.asks();
    Json layouts = Json::array();
    for (const LayoutInfo& l : data_.layouts) {
        Json missing = Json::array();
        for (const auto& m : l.missing) {
            Json places = Json::array();
            for (const auto& p : m.places) {
                const Mod* other = choices_.instead(p);
                places.push_back({{"part", p.part}, {"instead", other ? other->title : ""}});
            }
            missing.push_back({{"mod", m.mod}, {"from", m.from}, {"places", places}});
        }
        layouts.push_back({{"id", l.id}, {"title", l.title}, {"problem", l.problem}, {"missing", missing}});
    }
    for (const auto& p : data_.problems) problems.push_back(p);
    for (const auto& [about, what] : warnings_) problems.push_back(what);
    const ModStyle& s = data_.styles.at(CatalogData::kControls);
    const Json controls{{"id", CatalogData::kControls}, {"title", data_.controls.title}, {"parts", s.looks}, {"style", s.from}, {"earlier", earlier(s)}};
    return {{"mods", mods}, {"controls", controls}, {"functions", functions}, {"languages", choices_.languages()}, {"layout", layout}, {"layouts", layouts},
            {"toolbar", choices_.toolbar()}, {"triggers", data_.triggers}, {"settings", data_.settings}, {"theme", data_.theme}, {"problems", problems}, {"safe", safe_}};
}

std::string Catalog::worktreeFolder() const {
    std::string own = expandHome(text(data_.settings, "worktreeFolder", worktreesDir()));
    while (own.size() > 1 && own.ends_with('/')) own.pop_back();
    return own;
}

// 安全模式由最近打开的窗口决定。自带的内容很少，直接读取，不必让窗口等待通知
void Catalog::setSafe(bool safe) {
    if (safe == safe_) return;
    safe_ = safe;
    apply(readCatalog(dirs_, data_, safe_));
}

void Catalog::reloadAfter(std::uint64_t ms) {
    uv_timer_start(delay_.get(), [](uv_timer_t* t) { static_cast<Catalog*>(t->data)->reload(); }, ms, 0);
}

void Catalog::refresh(std::function<void()> then) {
    waiting_.push_back(std::move(then));
    reload();
}

void Catalog::reload() {
    again_ = reading_;
    if (reading_) return;
    reading_ = true;
    struct Work {
        uv_work_t req;
        Catalog* self;
        CatalogDirs dirs;
        CatalogData previous, result;
        bool safe;
        std::vector<std::function<void()>> then;
    };
    auto* w = new Work{{}, this, dirs_, data_, {}, safe_, std::exchange(waiting_, {})};
    w->req.data = w;
    uv_queue_work(
        loop_, &w->req,
        [](uv_work_t* r) {
            auto* w = static_cast<Work*>(r->data);
            w->result = readCatalog(w->dirs, w->previous, w->safe);
        },
        [](uv_work_t* r, int) {
            const std::unique_ptr<Work> w(static_cast<Work*>(r->data));
            Catalog& self = *w->self;
            self.reading_ = false;
            if (w->safe == self.safe_) self.apply(std::move(w->result));
            for (const auto& then : w->then) then();
            if (self.again_) self.reload();
        });
}

void Catalog::apply(CatalogData data) {
    const Json before = describe();
    const bool order = data.installed != data_.installed;
    data_ = std::move(data);
    if (choices_.noteInstalled() || order) saveState();
    watch();
    announce(before);
}

void Catalog::saveState() const {
    Json state{{"installed", data_.installed}};
    choices_.save(state);
    writeText(stateFile_, state.dump(2) + "\n");
}

void Catalog::announce(const Json& before) {
    Json now = describe();
    if (now == before) return;
    now["t"] = "catalog.changed";
    hub_.broadcast(now);
    for (const auto& f : listeners_) f();
}

void Catalog::warn(const std::string& about, const std::string& what) {
    const auto it = warnings_.find(about);
    if (what == (it != warnings_.end() ? it->second : "")) return;
    const Json before = describe();
    if (what.empty()) warnings_.erase(about);
    else warnings_[about] = what;
    announce(before);
}

void Catalog::watch() {
    bool added = false, missing = false;
    std::map<CatalogData::Folder, Handle<uv_fs_event_t>> next;
    for (const auto& f : data_.folders) {
        if (const auto it = watches_.find(f); it != watches_.end()) {
            next.emplace(f, std::move(it->second));
            continue;
        }
        Handle<uv_fs_event_t> h(new uv_fs_event_t);
        uv_fs_event_init(loop_, h.get());
        h->data = this;
        if (uv_fs_event_start(
                h.get(), [](uv_fs_event_t* h, const char*, int, int) { static_cast<Catalog*>(h->data)->reloadAfter(kSettleMs); },
                f.path.c_str(), 0) == 0) {
            added = true;
            next.emplace(f, std::move(h));
        } else {
            missing = true;  // 系统给每个用户的数量有限，可能被别的程序用完。下次读取时再试
        }
    }
    watches_ = std::move(next);
    // 读取之后、开始监视之前可能又有变化，再读取一次
    if (added) reloadAfter(kSettleMs);
    else if (missing && !uv_is_active(reinterpret_cast<uv_handle_t*>(delay_.get()))) reloadAfter(kLookMs);
}

}  // namespace cerdr
