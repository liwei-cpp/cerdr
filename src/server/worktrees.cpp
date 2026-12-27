#include "server/worktrees.h"

#include <filesystem>
#include <memory>

#include "common/paths.h"

namespace cerdr {
namespace {

constexpr int kLookMs = 20000, kChangeMs = 600000;

// 不是我们写的内容时为空
Json resultOf(const Json& ran) {
    const Json answer = Json::parse(text(ran, "out"), nullptr, false);
    return answer.is_object() ? answer : Json::object();
}

}  // namespace

Worktrees::Worktrees(uv_loop_t* loop, Hub& hub, const Catalog& catalog, std::string dir)
    : loop_(loop), hub_(hub), catalog_(catalog), dir_(std::move(dir)) {
    hub.onRequest("worktree.look", [this](const Request& r) {
        run(r, {{"do", "look"}, {"folder", text(r.params, "folder")}}, kLookMs, [] {});
    });
    hub.onRequest("worktree.create", [this](const Request& r) {
        creating_.add([this, r](Turns::Done done) {
            run(r, {{"do", "create"}, {"folder", text(r.params, "folder")}, {"branch", text(r.params, "branch")},
                    {"under", catalog_.worktreeFolder()}}, kChangeMs, done);
        });
    });
    hub.onRequest("worktree.list", [this](const Request& r) {
        run(r, clean("list", r.params), kLookMs, [] {});
    });
    hub.onRequest("worktree.remove", [this](const Request& r) {
        removing_.add([this, r](Turns::Done done) {
            run(r, clean("remove", r.params), kChangeMs, done);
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

void Worktrees::run(const Request& r, Json job, int limitMs, Turns::Done done) {
    hub_.call(0, "command.run", {{"argv", {siblingProgram("cerdr-server"), "--worktree", job.dump()}}, {"cwd", "/"}, {"timeout", limitMs}},
              [r, done = std::move(done)](const Json& ran, const RequestError* e) {
                  const Json answer = e ? Json::object() : resultOf(ran);
                  if (answer.contains("ok")) r.ok(answer["ok"]);
                  else if (answer.contains("err")) r.fail(text(answer["err"], "code"), text(answer["err"], "message"));
                  else if (e) r.fail(e->code, e->code == "timeout" ? "git 一直没有完成" : e->what());
                  else r.fail("failed", "git 意外结束：" + text(ran, "err"));
                  done();
              });
}

}  // namespace cerdr
