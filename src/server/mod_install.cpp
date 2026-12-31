#include "server/mod_install.h"

#include <cstdlib>
#include <filesystem>

#include "common/paths.h"
#include "common/say.h"
#include "server/git_run.h"
#include "server/interface_version.h"
#include "server/text_file.h"

namespace fs = std::filesystem;

namespace cerdr {
namespace {

void clone(const std::string& url, const fs::path& to) {
    // 只允许这几种方式：其它的写法能让 git 执行命令
    Strings args{"-c", "protocol.allow=never"};
    for (const char* way : {"https", "ssh", "file"}) args.insert(args.end(), {"-c", std::string("protocol.") + way + ".allow=always"});
    args.insert(args.end(), {"clone", "--quiet", "--depth", "1", "--", url, to.string()});
    if (const Result r = git(to.parent_path().string(), args); r.code != 0) throw Failure("failed", say("不能取得 {}：{}", url, reason(r)));
}

void install(const std::string& id, const std::string& from, const fs::path& into) {
    const fs::path place = into / id, fresh = into / (".new-" + id);  // 以点开头的不会当成 mod
    std::error_code ec;
    if (fs::exists(fs::symlink_status(place, ec))) throw Failure("exists", say("已经有 {}", place.string()));
    fs::remove_all(fresh, ec);  // 上次没有做完的
    const auto hash = from.find('#');
    clone(expandHome(from.substr(0, hash)), fresh);

    const fs::path root = fs::canonical(fresh);
    const fs::path mod = hash == std::string::npos ? root : fs::weakly_canonical(root / from.substr(hash + 1));
    if (!(mod.string() + "/").starts_with(root.string() + "/")) throw Failure("failed", say("{} 中的子目录不在仓库里", from));
    const auto found = readText((mod / "mod.json").string());
    if (!found) throw Failure("failed", say("{} 中没有 mod.json", from));
    const Json j = Json::parse(*found, nullptr, false, true);
    if (!j.is_object() || text(j, "id") != id) throw Failure("failed", say("{} 中的 mod 不是 {}", from, id));
    if (const std::string wrong = interfaceProblem(j); !wrong.empty()) throw Failure("failed", wrong);
    fs::rename(mod, place);
}

}  // namespace

Json installMods(const Json& p) {
    // 没有终端可以输入密码，也不弹出窗口询问
    ::setenv("GIT_TERMINAL_PROMPT", "0", 1);
    ::setenv("GIT_ASKPASS", "true", 1);
    ::setenv("GIT_SSH_COMMAND", "ssh -oBatchMode=yes", 0);
    const fs::path into = text(p, "into");
    fs::create_directories(into);
    Json done{{"installed", Json::array()}, {"failed", Json::array()}};
    for (const Json& m : p.at("mods")) {
        const std::string id = text(m, "mod");
        std::string wrong;
        try {
            install(id, text(m, "from"), into);
        } catch (const std::exception& e) {
            wrong = e.what();
        }
        std::error_code ec;
        fs::remove_all(into / (".new-" + id), ec);
        if (wrong.empty()) done["installed"].push_back(id);
        else done["failed"].push_back({{"mod", id}, {"message", wrong}});
    }
    return done;
}

}  // namespace cerdr
