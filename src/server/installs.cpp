#include "server/installs.h"

#include <algorithm>

#include "server/job.h"

namespace cerdr {
namespace {
constexpr int kLimitMs = 300000;
}

Installs::Installs(Hub& hub, const Catalog& catalog) {
    hub.onLocalRequest("layout.install", [this, &hub, &catalog](const Request& r) {
        const auto wanted = r.params.value("mods", std::vector<std::string>{});  // 写错时在这里就报告
        turns_.add([&hub, &catalog, r, wanted](Turns::Done done) {
            // 只安装用户选中的。地址只用 layout 中写的，窗口已经给用户看过
            const auto& all = catalog.data().layouts;
            const auto l = std::ranges::find(all, text(r.params, "name"), &LayoutInfo::id);
            Json mods = Json::array();
            if (l != all.end())
                for (const auto& m : l->missing)
                    if (!m.from.empty() && std::ranges::count(wanted, m.mod)) mods.push_back({{"mod", m.mod}, {"from", m.from}});
            startJob(hub, r, {{"do", "install"}, {"mods", mods}, {"into", catalog.dirs().config + "/mods"}}, kLimitMs, done);
        });
    });
}

}  // namespace cerdr
