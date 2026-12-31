#include "server/crashes.h"

#include "common/say.h"
#include "server/text_file.h"

namespace cerdr {
namespace {

constexpr int kTimes = 2;                  // 连续几次以后停用
constexpr std::uint64_t kSettleMs = 10000;  // 加载以后这么久没有问题，就不再怀疑它

}  // namespace

Crashes::Crashes(uv_loop_t* loop, Hub& hub, const Catalog& catalog, std::string stateFile)
    : loop_(loop), hub_(hub), catalog_(catalog), stateFile_(std::move(stateFile)) {
    if (const auto saved = readText(stateFile_)) {
        const Json all = Json::parse(*saved, nullptr, false);
        if (all.is_object())
            for (const auto& [mod, c] : all.items())
                if (c.is_object()) counts_[mod] = {text(c, "revision"), c.value("times", 0)};
    }
    for (const auto& [mod, c] : counts_)
        if (c.times >= kTimes) disable(mod);

    hub.onLocalRequest("mod.loading", [this](const Request& r) {
        windows_[r.clientSerial()].loading = text(r.params, "mod");
        r.ok();
    });
    hub.onLocalRequest("mod.loaded", [this](const Request& r) {
        Window& w = windows_[r.clientSerial()];
        w.loading.clear();
        w.loaded[text(r.params, "mod")] = uv_now(loop_);
        r.ok();
    });
    hub.onLocalRequest("window.leaving", [this](const Request& r) {
        // 正常关闭，说明其中的 mod 都没有问题
        Window& w = windows_[r.clientSerial()];
        w.loading.clear();
        for (auto& [_, since] : w.loaded) since = 0;
        r.ok();
    });
    hub.onClosed([this](Connection& c) {
        if (const auto it = windows_.find(c.serial); it != windows_.end()) closed(windows_.extract(it).mapped());
    });
}

std::string Crashes::revision(const std::string& mod) const {
    const Mod* m = catalog_.data().mod(mod);
    return m ? m->revision : "";
}

void Crashes::closed(const Window& w) {
    bool changed = false;
    const auto suspect = [&](const std::string& mod) {
        const std::string now = revision(mod);
        if (now.empty()) return;
        Count& c = counts_[mod];
        c = {now, c.revision == now ? c.times + 1 : 1};
        changed = true;
        if (c.times >= kTimes) disable(mod);
    };
    if (!w.loading.empty()) suspect(w.loading);
    for (const auto& [mod, since] : w.loaded) {
        // 正在加载另一个时崩溃，与已经加载好的无关
        if (w.loading.empty() && since && uv_now(loop_) - since < kSettleMs) suspect(mod);
        else if (mod != w.loading) changed |= counts_.erase(mod) > 0;
    }
    if (changed) save();
}

void Crashes::disable(const std::string& mod) {
    const Mod* m = catalog_.data().mod(mod);
    if (!m || m->revision != counts_[mod].revision) return;  // 已经改过，再给它机会
    hub_.call(0, "mod.failed",
              {{"mod", mod}, {"revision", m->revision},
               {"message", say("打开“{}”后窗口连续两次意外退出，已经停用它。修改它的文件后会重新加载", m->title)}},
              [](const Json&, const RequestError*) {});
}

void Crashes::save() const {
    Json all = Json::object();
    for (const auto& [mod, c] : counts_) all[mod] = {{"revision", c.revision}, {"times", c.times}};
    writeText(stateFile_, all.dump(2) + "\n");
}

}  // namespace cerdr
