#include "server/worktrees.h"

#include <filesystem>
#include <memory>

#include "server/job.h"

namespace cerdr {
namespace {

constexpr int kLookMs = 20000, kChangeMs = 600000;

}  // namespace

Worktrees::Worktrees(uv_loop_t* loop, Hub& hub, const Catalog& catalog, std::string dir)
    : loop_(loop), hub_(hub), catalog_(catalog), dir_(std::move(dir)) {
    hub.onRequest("worktree.look", [this](const Request& r) {
        startJob(hub_, r, {{"do", "look"}, {"folder", text(r.params, "folder")}}, kLookMs);
    });
    hub.onRequest("worktree.create", [this](const Request& r) {
        creating_.add([this, r](Turns::Done done) {
            startJob(hub_, r, {{"do", "create"}, {"folder", text(r.params, "folder")}, {"branch", text(r.params, "branch")},
                    {"under", catalog_.worktreeFolder()}}, kChangeMs, done);
        });
    });
    hub.onRequest("worktree.list", [this](const Request& r) {
        startJob(hub_, r, clean("list", r.params), kLookMs);
    });
    hub.onRequest("worktree.remove", [this](const Request& r) {
        removing_.add([this, r](Turns::Done done) {
            startJob(hub_, r, clean("remove", r.params), kChangeMs, done);
        });
    });
    hub.onRequest("worktree.missing", [this](const Request& r) {
        const auto paths = std::make_shared<std::vector<std::string>>(r.params.at("paths").get<std::vector<std::string>>());
        inBackground(loop_, [paths] {
            namespace fs = std::filesystem;
            std::error_code ec;
            std::erase_if(*paths, [&](const std::string& p) { return fs::status(p + "/.git", ec).type() != fs::file_type::not_found; });
        }, [r, paths] { r.ok({{"missing", *paths}}); });
    });
}

// 列出和删除的参数，见 worktree_clean.h
Json Worktrees::clean(const char* what, const Json& given) const {
    Json job{{"do", what}, {"folder", text(given, "folder")}, {"under", catalog_.worktreeFolder()}, {"dir", dir_}};
    for (const char* k : {"worktrees", "terms"})
        if (given.contains(k)) job[k] = given[k];
    return job;
}

}  // namespace cerdr
