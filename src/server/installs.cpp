#include "server/installs.h"

#include <algorithm>

#include "common/say.h"
#include "server/job.h"

namespace cerdr {
namespace {
constexpr int kLimitMs = 300000;
}

Installs::Installs(Hub& hub, const Catalog& catalog, std::string cache) : hub_(hub), catalog_(catalog), cache_(std::move(cache)) {
    // 只看文件，不必等正在下载的
    hub.onLocalRequest("package.list", [this](const Request& r) { start(r, {{"do", "package.list"}}, [] {}); });
    hub.onLocalRequest("package.look", [this](const Request& r) {
        Json from = Json::array();
        for (const Json& f : r.params.at("from")) from.push_back({{"from", f.at("from").get<std::string>()}, {"latest", flag(f, "latest")}});  // 写错时在这里就报告
        const bool cached = flag(r.params, "cached");
        turns_.add([this, r, from, cached](Turns::Done done) { start(r, {{"do", "package.look"}, {"from", from}, {"cached", cached}}, done); });
    });
    hub.onLocalRequest("package.install", [this](const Request& r) {
        const Json items = r.params.at("items").get<std::vector<Json>>();
        turns_.add([this, r, items](Turns::Done done) { start(r, {{"do", "package.install"}, {"items", items}}, done); });
    });
    for (const std::string what : {"package.swap", "package.remove"})
        hub.onLocalRequest(what, [this, what](const Request& r) {
            const Json job{{"do", what}, {"kind", text(r.params, "kind")}, {"id", text(r.params, "id")}};
            turns_.add([this, r, job](Turns::Done done) {
                // 删掉以后窗口还是原来的样子，下次打开却变了，说不清是为什么
                if (text(job, "do") == "package.remove" && text(job, "kind") == "layout" && catalog_.data().layoutId == text(job, "id")) {
                    r.fail("in_use", say("正在使用这个 layout，请先换成别的"));
                    return done();
                }
                start(r, job, done);
            });
        });
    hub.onLocalRequest("layout.install", [this](const Request& r) {
        const auto wanted = r.params.value("mods", std::vector<std::string>{});
        turns_.add([this, r, wanted](Turns::Done done) {
            // 只安装用户选中的。地址只用 layout 中写的，窗口已经给用户看过
            const auto& all = catalog_.data().layouts;
            const auto l = std::ranges::find(all, text(r.params, "name"), &LayoutInfo::id);
            Json mods = Json::array();
            if (l != all.end())
                for (const auto& m : l->missing)
                    if (!m.from.empty() && std::ranges::count(wanted, m.mod)) mods.push_back({{"mod", m.mod}, {"from", m.from}});
            start(r, {{"do", "package.missing"}, {"mods", mods}}, done);
        });
    });
}

void Installs::start(const Request& r, Json job, Turns::Done done) {
    job["config"] = catalog_.dirs().config;
    job["cache"] = cache_;
    startJob(hub_, r, std::move(job), kLimitMs, std::move(done));
}

}  // namespace cerdr
