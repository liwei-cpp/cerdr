#include "server/status.h"

#include <algorithm>
#include <vector>

namespace cerdr {
namespace {

constexpr std::size_t kMaxRecords = 128;

bool isBeneath(std::string_view id, std::string_view parent) {
    return id == parent || (id.size() > parent.size() && id.starts_with(parent) &&
                            id[parent.size()] == '/');
}

int rank(ProgramState s) {
    switch (s) {
        case ProgramState::Blocked: return 5;
        case ProgramState::Error: return 4;
        case ProgramState::Working: return 3;
        case ProgramState::Done: return 2;
        default: return 1;
    }
}

struct Decoded {
    char32_t point;
    std::size_t size;
};

// 无效的字节按单个字节跳过
std::optional<Decoded> decode(std::string_view s) {
    const auto b = [&](std::size_t i) { return static_cast<unsigned char>(s[i]); };
    const std::size_t n = b(0) < 0x80 ? 1 : (b(0) >> 5) == 6 ? 2 : (b(0) >> 4) == 14 ? 3
                        : (b(0) >> 3) == 30 ? 4 : 0;
    if (n == 0 || n > s.size()) return {};
    char32_t c = n == 1 ? b(0) : b(0) & (0x7f >> n);
    for (std::size_t i = 1; i < n; ++i) {
        if ((b(i) >> 6) != 2) return {};
        c = c << 6 | (b(i) & 0x3f);
    }
    return Decoded{c, n};
}

bool isHidden(char32_t c) {
    return c < 0x20 || (c >= 0x7f && c < 0xa0) || c == 0x061c || (c >= 0x200b && c <= 0x200f) ||
           (c >= 0x2028 && c <= 0x202e) || (c >= 0x2060 && c <= 0x206f) || c == 0xfeff;
}

}  // namespace

void StatusBook::apply(StatusReport r, std::uint64_t now) {
    if (r.state == ProgramState::Clear) {
        if (r.id.empty())
            records_.clear();
        else
            std::erase_if(records_, [&](const auto& e) { return isBeneath(e.first, r.id); });
    } else {
        ended_ = false;
        const std::string id = r.id;
        records_[id] = {std::move(r), now};
        if (records_.size() > kMaxRecords)
            records_.erase(std::ranges::min_element(
                records_, {}, [](const auto& e) { return e.second.updated; }));
    }
    updateSince(now);
}

void StatusBook::programEnded(std::uint64_t now) {
    ended_ = true;
    std::erase_if(records_, [](const auto& e) {
        const ProgramState s = e.second.report.state;
        return s != ProgramState::Done && s != ProgramState::Error;
    });
    updateSince(now);
}

void StatusBook::markSeen(std::uint64_t now) {
    std::erase_if(records_, [this](auto& e) {
        ProgramState& s = e.second.report.state;
        if (s != ProgramState::Done && s != ProgramState::Error) return false;
        s = ProgramState::Idle;  // 程序还在，只是没有事情需要用户知道
        return ended_;
    });
    updateSince(now);
}

const StatusBook::Record* StatusBook::top() const {
    const Record* best = nullptr;
    for (const auto& [id, r] : records_)
        if (!best || rank(r.report.state) > rank(best->report.state) ||
            (rank(r.report.state) == rank(best->report.state) && !best->report.id.empty() &&
             r.updated > best->updated))
            best = &r;
    // 任何一件事在等用户，都要让用户知道；除此之外以程序对自身的报告为准，
    // 例如一项子任务出错而程序仍在继续工作，不必打扰用户
    if (best && best->report.state != ProgramState::Blocked)
        if (const auto root = records_.find(""); root != records_.end()) return &root->second;
    return best;
}

void StatusBook::updateSince(std::uint64_t now) {
    const Record* t = top();
    const auto state = t ? std::optional(t->report.state) : std::nullopt;
    if (state == state_) return;
    state_ = state;
    since_ = now;
}

std::optional<StatusBook::Summary> StatusBook::summary() const {
    const Record* t = top();
    if (!t) return {};
    Summary s{t->report, since_};
    // 没有说明程序名称时，沿用最近的上级
    for (std::string id = s.report.id; s.report.app.empty() && !id.empty();) {
        const auto slash = id.rfind('/');
        id = slash == std::string::npos ? "" : id.substr(0, slash);
        if (const auto it = records_.find(id); it != records_.end()) s.report.app = it->second.report.app;
    }
    return s;
}

std::string cleanText(std::string_view s, std::size_t maxChars) {
    std::string out;
    std::size_t count = 0;
    while (!s.empty()) {
        const auto d = decode(s);
        if (!d) {
            s.remove_prefix(1);
            continue;
        }
        if (d->point == '\n' || d->point == '\t') {
            if (!out.empty() && out.back() != ' ') out += ' ';
        } else if (!isHidden(d->point)) {
            if (count++ == maxChars) return out + "…";
            out += s.substr(0, d->size);
        }
        s.remove_prefix(d->size);
    }
    return out;
}

std::string cleanTitle(std::string_view title) {
    std::string t = cleanText(title);
    const auto d = t.empty() ? std::nullopt : decode(t);
    if (!d || t.size() <= d->size || t[d->size] != ' ') return t;
    const char32_t c = d->point;
    const bool spinner = (c >= 0x2800 && c <= 0x28ff) || (c >= 0x25d0 && c <= 0x25d3) || c == 0xb7 ||
                         c == '*' || c == 0x2722 || c == 0x2733 || c == 0x2736 || c == 0x273b ||
                         c == 0x273d;
    return spinner ? t.substr(d->size + 1) : t;
}

const char* stateName(ProgramState s) {
    switch (s) {
        case ProgramState::Idle: return "idle";
        case ProgramState::Working: return "working";
        case ProgramState::Done: return "done";
        case ProgramState::Blocked: return "blocked";
        case ProgramState::Error: return "error";
        case ProgramState::Clear: break;
    }
    return "clear";
}

}  // namespace cerdr
