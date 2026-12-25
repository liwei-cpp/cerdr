#include "server/files.h"

#include "server/git_branch.h"

namespace cerdr {
namespace {
constexpr std::uint64_t kFreshMs = 900;     // 在此时间内不重复读取
constexpr std::uint64_t kForgetMs = 60000;  // 超过此时间没有人用到，就不再记住
}  // namespace

std::string Files::branch(const std::string& folder) {
    const std::uint64_t now = uv_now(loop_);
    std::erase_if(branches_, [&](const auto& e) {
        return !e.second.pending && now - e.second.asked > kForgetMs;
    });
    const auto [it, isNew] = branches_.try_emplace(folder);
    Entry& e = it->second;
    e.asked = now;
    if (e.pending || (!isNew && now - e.checked < kFreshMs)) return e.branch;

    struct Work {
        uv_work_t req;
        Files* self;
        std::string folder, branch;
    };
    auto* w = new Work{{}, this, folder, {}};
    w->req.data = w;
    e.pending = true;
    uv_queue_work(
        loop_, &w->req,
        [](uv_work_t* r) {
            auto* w = static_cast<Work*>(r->data);
            w->branch = gitBranch(w->folder);
        },
        [](uv_work_t* r, int) {
            const std::unique_ptr<Work> w(static_cast<Work*>(r->data));
            Entry& e = w->self->branches_[w->folder];
            e.pending = false;
            e.checked = uv_now(w->self->loop_);
            if (e.branch == w->branch) return;
            e.branch = w->branch;
            if (w->self->branchChanged) w->self->branchChanged(w->folder, w->branch);
        });
    return e.branch;
}

}  // namespace cerdr
