#include "server/files.h"

namespace cerdr {
namespace {
constexpr std::uint64_t kFreshMs = 900;     // 在此时间内不重复读取
constexpr std::uint64_t kForgetMs = 60000;  // 超过此时间没有人用到，就不再记住
}  // namespace

GitPlace Files::git(const std::string& folder) {
    const std::uint64_t now = uv_now(loop_);
    std::erase_if(folders_, [&](const auto& e) {
        return !e.second.pending && now - e.second.asked > kForgetMs;
    });
    const auto [it, isNew] = folders_.try_emplace(folder);
    Entry& e = it->second;
    e.asked = now;
    if (e.pending || (!isNew && now - e.checked < kFreshMs)) return e.git;

    struct Work {
        uv_work_t req;
        Files* self;
        std::string folder;
        GitPlace git;
    };
    auto* w = new Work{{}, this, folder, {}};
    w->req.data = w;
    e.pending = true;
    uv_queue_work(
        loop_, &w->req,
        [](uv_work_t* r) {
            auto* w = static_cast<Work*>(r->data);
            w->git = gitPlace(w->folder);
        },
        [](uv_work_t* r, int) {
            const std::unique_ptr<Work> w(static_cast<Work*>(r->data));
            Entry& e = w->self->folders_[w->folder];
            e.pending = false;
            e.checked = uv_now(w->self->loop_);
            if (e.git == w->git) return;
            e.git = w->git;
            if (w->self->gitChanged) w->self->gitChanged(w->folder, w->git);
        });
    return e.git;
}

}  // namespace cerdr
