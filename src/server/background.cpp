#include "server/background.h"

#include <memory>
#include <utility>

namespace cerdr {

void inBackground(uv_loop_t* loop, std::function<void()> work, std::function<void()> then) {
    struct Work {
        uv_work_t req;
        std::function<void()> work, then;
    };
    auto* w = new Work{{}, std::move(work), std::move(then)};
    w->req.data = w;
    uv_queue_work(
        loop, &w->req, [](uv_work_t* r) { static_cast<Work*>(r->data)->work(); },
        [](uv_work_t* r, int) {
            const std::unique_ptr<Work> w(static_cast<Work*>(r->data));
            w->then();
        });
}

void Turns::add(std::function<void(Done)> step) {
    steps_.push_back(std::move(step));
    if (!busy_) next();
}

void Turns::next() {
    busy_ = !steps_.empty();
    if (!busy_) return;
    const auto step = std::move(steps_.front());
    steps_.pop_front();
    step([this] { next(); });
}

}  // namespace cerdr
