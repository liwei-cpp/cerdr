#include "server/catalog.h"

#include <filesystem>
#include <fstream>
#include <memory>

namespace fs = std::filesystem;

namespace cerdr {
namespace {
constexpr std::uint64_t kSettleMs = 120;  // 保存文件常分成几步，等停止变化后再读取
}

Catalog::Catalog(uv_loop_t* loop, Hub& hub, CatalogDirs dirs, std::string stateFile)
    : loop_(loop), hub_(hub), dirs_(std::move(dirs)), stateFile_(std::move(stateFile)) {
    delay_.reset(new uv_timer_t);
    uv_timer_init(loop_, delay_.get());
    delay_->data = this;

    // 预先建立目录，用户放入文件后就能发现
    std::error_code ec;
    for (const char* d : {"mods", "functions", "layouts"}) fs::create_directories(fs::path(dirs_.config) / d, ec);
    if (std::ifstream in(stateFile_); in)
        if (const Json j = Json::parse(in, nullptr, false); j.is_object()) {
            for (const Json& id : j.value("installed", Json::array()))
                if (id.is_string()) data_.installed.push_back(id.get<std::string>());
            for (const Json& r : j.value("recent", Json::array()))
                if (r.is_object()) recent_.push_back({text(r, "mod"), num(r, "used", 0)});
        }
    apply(readCatalog(dirs_, data_, safe_));

    hub.onLocalRequest("catalog.get", [this](const Request& r) {
        if (r.params.contains("safe")) setSafe(flag(r.params, "safe"));
        r.ok(describe());
    });
    hub.onLocalRequest("mod.used", [this](const Request& r) {
        use(text(r.params, "mod"));
        r.ok();
    });
}

// 用户主动打开了一个 mod
void Catalog::use(const std::string& mod) {
    const Json before = describe();
    const auto old = recent_;
    data_.markUsed(recent_, mod);
    if (recent_ == old) return;
    saveState();
    announce(before);
}

Json Catalog::describe() const {
    Json d = data_.describe(recent_);
    d["safe"] = safe_;
    return d;
}

// 安全模式由最近打开的窗口决定。自带的内容很少，直接读取，不必让窗口等待通知
void Catalog::setSafe(bool safe) {
    if (safe == safe_) return;
    safe_ = safe;
    apply(readCatalog(dirs_, data_, safe_));
}

void Catalog::changed() {
    uv_timer_start(delay_.get(), [](uv_timer_t* t) { static_cast<Catalog*>(t->data)->reload(); }, kSettleMs, 0);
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
    };
    auto* w = new Work{{}, this, dirs_, data_, {}, safe_};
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
            if (self.again_) self.reload();
        });
}

void Catalog::apply(CatalogData data) {
    const Json before = describe();
    const bool order = data.installed != data_.installed;
    data_ = std::move(data);
    if (order) saveState();
    watch();
    announce(before);
}

void Catalog::saveState() const {
    Json recent = Json::array();
    for (const Recent& r : recent_) recent.push_back({{"mod", r.mod}, {"used", r.used}});
    std::error_code ec;
    fs::create_directories(fs::path(stateFile_).parent_path(), ec);
    const std::string temporary = stateFile_ + ".new";
    std::ofstream(temporary) << Json{{"installed", data_.installed}, {"recent", recent}}.dump(2) << '\n';
    fs::rename(temporary, stateFile_, ec);
}

void Catalog::announce(const Json& before) {
    Json now = describe();
    if (now == before) return;
    now["t"] = "catalog.changed";
    hub_.broadcast(now);
    for (const auto& f : listeners_) f();
}

void Catalog::watch() {
    bool added = false;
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
                h.get(), [](uv_fs_event_t* h, const char*, int, int) { static_cast<Catalog*>(h->data)->changed(); },
                f.path.c_str(), 0) == 0)
            added = true;
        next.emplace(f, std::move(h));
    }
    watches_ = std::move(next);
    // 读取之后、开始监视之前可能又有变化，再读取一次
    if (added) changed();
}

}  // namespace cerdr
