#include "server/job.h"

#include <cstdio>
#include <cstdlib>

#include "common/paths.h"
#include "common/say.h"
#include "server/git_run.h"
#include "server/package_job.h"
#include "server/worktree_job.h"

namespace cerdr {

int jobMain(const std::string& given) {
    // 后台程序可能是从 git 的 hook 等地方启动的
    for (const char* k : {"GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE", "GIT_COMMON_DIR"}) ::unsetenv(k);
    Json answer;
    try {
        const Json p = Json::parse(given);
        setLanguage(text(p, "language"));
        answer["ok"] = text(p, "do").starts_with("package.") ? packageJob(p) : worktreeJob(p);
    } catch (const Failure& e) {
        answer["err"] = {{"code", e.code}, {"message", e.what()}};
    } catch (const std::exception& e) {
        answer["err"] = {{"code", "failed"}, {"message", e.what()}};
    }
    std::printf("%s\n", answer.dump(-1, ' ', false, Json::error_handler_t::replace).c_str());
    return 0;
}

void startJob(Hub& hub, const Request& r, Json job, int limitMs, Turns::Done done) {
    job["language"] = currentLanguage();
    hub.call(0, "command.run", {{"argv", {siblingProgram("cerdr-server"), "--job", job.dump()}}, {"cwd", "/"}, {"timeout", limitMs}},
             [r, done = std::move(done)](const Json& ran, const RequestError* e) {
                 Json answer = e ? Json::object() : Json::parse(text(ran, "out"), nullptr, false);
                 if (!answer.is_object()) answer = Json::object();  // 不是我们写的内容
                 if (answer.contains("ok")) r.ok(answer["ok"]);
                 else if (answer.contains("err")) r.fail(text(answer["err"], "code"), text(answer["err"], "message"));
                 else if (e) r.fail(e->code, e->code == "timeout" ? say("git 一直没有完成") : e->what());
                 else r.fail("failed", say("git 意外结束：{}", text(ran, "err")));
                 done();
             });
}

}  // namespace cerdr
