#include "server/worktree_clean.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <regex>
#include <semaphore>
#include <set>
#include <thread>

#include "common/address.h"
#include "common/process.h"
#include "common/say.h"
#include "server/git_run.h"
#include "server/text_file.h"

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace cerdr {
namespace {

constexpr const char* kOwn = "cerdr";          // 我们的记号，内容是一起新建的分支
constexpr const char* kClaude = "CLAUDE_BASE";  // Claude Code 的记号
constexpr auto kWaitLimit = 5s;                // 等程序结束，比关闭终端的时限长

// git 的记录中的一个
struct Tree {
    std::string path, project;
    std::string commit, branch;  // 没有停在分支上时 branch 为空
    std::optional<std::string> lock;  // 锁住的原因
    bool gone = false;           // 目录已经不在

    std::string name() const { return branch.empty() ? fs::path(path).filename().string() : branch; }
};

// 第一个是主目录
std::vector<Tree> treesOf(const std::string& project) {
    std::vector<Tree> all;
    std::error_code ec;
    for (const std::string& line : split(git(project, {"worktree", "list", "--porcelain", "-z"}).out, '\0')) {
        const auto space = line.find(' ');
        const std::string key = line.substr(0, space), value = space == std::string::npos ? "" : line.substr(space + 1);
        if (key == "worktree") {
            all.push_back({value, project, {}, {}, {}, !fs::exists(value + "/.git", ec)});
        } else if (all.empty()) {
            continue;
        } else if (key == "HEAD") {
            all.back().commit = value;
        } else if (key == "branch") {
            all.back().branch = value.substr(std::string("refs/heads/").size());
        } else if (key == "locked") {
            all.back().lock = value;
        }
    }
    return all;
}

// git 为这个 worktree 保存记录的目录
fs::path recordOf(const std::string& path) {
    const Strings lines = split(readText(path + "/.git").value_or(""), '\n');
    return !lines.empty() && lines[0].starts_with("gitdir: ") ? fs::path(path) / lines[0].substr(8) : fs::path();
}

// 这个目录下各个子模块的 git 目录，包括子模块里的子模块
void findModules(const fs::path& folder, std::vector<fs::path>& found) {
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(folder, ec)) {
        if (!e.is_directory(ec)) continue;
        const bool git = fs::exists(e.path() / "HEAD", ec);  // 子模块的名称里可以有“/”，不是的话再往下找
        if (git) found.push_back(e.path());
        findModules(git ? e.path() / "modules" : e.path(), found);
    }
}

// 子模块里有几个提交还没有推送。每个 worktree 的子模块各有一份，存在它的记录里，会一起删掉，
// 所以 git 自己不肯删除有子模块的
int unpushedIn(const std::string& worktree) {
    const fs::path record = recordOf(worktree);
    if (record.empty()) return 0;
    std::vector<fs::path> modules;
    findModules(record / "modules", modules);
    int all = 0;
    for (const fs::path& m : modules) {
        const Result r = git(m.string(), {"--git-dir=.", "--work-tree=.", "rev-list", "--count", "HEAD", "--branches", "--glob=refs/stash", "--not", "--remotes", "--"});  // 目录里有名叫 HEAD 的文件，git 2.43 要有 -- 才分得清
        all += r.code == 0 ? std::stoi(r.out) : 1;  // 不能确定时当作有
    }
    return all;
}

struct Maker {
    std::string by;      // cerdr、claude，不知道时为空
    std::string branch;  // 与它一起新建的分支
};

Maker makerOf(const Tree& t, const std::string& under) {
    const fs::path record = recordOf(t.path);
    std::error_code ec;
    if (!record.empty() && fs::exists(record / kOwn, ec)) return {"cerdr", readText((record / kOwn).string()).value_or("")};
    if (!under.empty() && t.path.starts_with(under + "/")) return {"cerdr", {}};
    if ((!record.empty() && fs::exists(record / kClaude, ec)) || t.path.starts_with(t.project + "/.claude/worktrees/"))
        return {"claude", t.branch.starts_with("worktree-") ? t.branch : ""};
    return {};
}

// commit 的历史中，有几个提交在别处找不到。without 是不算数的分支，others 是其它 worktree 停在的提交
int onlyIn(const std::string& project, const std::string& commit, const Strings& without, const Strings& others) {
    if (commit.find_first_not_of('0') == std::string::npos) return 0;  // 还没有任何提交
    Strings args{"rev-list", "--count", commit, "--not"};
    for (const std::string& b : without) args.push_back("--exclude=" + b);
    args.insert(args.end(), {"--branches", "--tags", "--remotes"});
    args.insert(args.end(), others.begin(), others.end());
    const Result r = git(project, args);
    if (r.code != 0) throw Failure("failed", reason(r));
    return std::stoi(r.out);
}

// ---- 谁在使用 ----

// 即将关闭的终端
struct Closing {
    std::string dir;              // 我们的 server 的目录
    std::set<std::string> terms;  // 终端的编号，不包括机器名

    explicit Closing(const Json& p) : dir(text(p, "dir")) {
        for (const Json& t : p.value("terms", Json::array()))
            if (t.is_string()) terms.insert(t.get<std::string>());
    }
    // 程序在哪个终端里，不在我们的终端里时为空。环境变量会被继承，因此与终端分离的后台程序也认得出来
    std::optional<TermAddr> termOf(pid_t pid) const {
        if (environmentOf(pid, "CERDR_DIR") != dir) return {};
        return TermAddr::parse(environmentOf(pid, "CERDR_TERM"));
    }
};

// 锁的说明里写着是哪个程序，例如“claude session foo (pid 12 start 345)”。它还在运行时返回编号
pid_t lockedBy(const std::string& lock, bool& known) {
    static const std::regex form(R"(\(pid (\d{1,9})(?: start (\d{1,18}))?\))");
    std::smatch m;
    known = std::regex_search(lock, m, form);
    if (!known) return 0;
    const pid_t pid = std::stoi(m[1]);
    const std::uint64_t start = startOf(pid);
    return start && (!m[2].matched || start == std::stoull(m[2])) ? pid : 0;
}

struct User {
    std::string name;  // 程序的名称
    std::string term;  // 所在的终端，不在我们的终端里时为空
    auto operator<=>(const User&) const = default;
};
void to_json(Json& j, const User& u) { j = {{"name", u.name}, {"term", u.term}}; }

struct Use {
    std::set<User> programs;  // 正在使用它的程序
    std::string lock;         // 不是由程序锁住的，说明原因
};

Use useOf(const Tree& t, const std::vector<Program>& running, const Closing& closing) {
    Use use;
    std::map<pid_t, std::string> unknown;
    // 不能确定它在哪个终端里时返回 false
    const auto add = [&](pid_t pid, const std::string& name) {
        const auto term = closing.termOf(pid);
        if (term && !closing.terms.contains(term->id())) use.programs.insert({name, term->str()});
        return term || ended(pid);
    };
    const auto look = [&](pid_t pid, const std::string& name) {
        if (!add(pid, name)) unknown.emplace(pid, name);
    };
    for (const Program& p : running)
        if (p.folder == t.path || p.folder.starts_with(t.path + "/")) look(p.pid, p.name);
    bool known = true;
    const pid_t pid = t.lock ? lockedBy(*t.lock, known) : 0;
    if (!known) use.lock = t.lock->empty() ? say("没有写原因") : *t.lock;
    if (pid) {
        const auto p = std::ranges::find(running, pid, &Program::pid);
        look(pid, p != running.end() ? p->name : say("程序 {}", pid));
    }
    // 认不出的可能刚好在启动或者结束，过一会儿再看：已经不在的不算正在使用
    for (int i = 0; i < 5 && !unknown.empty(); ++i) {
        std::this_thread::sleep_for(20ms);
        std::erase_if(unknown, [&](const auto& one) { return add(one.first, one.second); });
    }
    for (const auto& [pid, name] : unknown) use.programs.insert({name, ""});
    return use;
}

std::string namesOf(const std::set<User>& users) {
    std::set<std::string> all;  // 几个终端里可能有同样的程序
    for (const User& u : users) all.insert(u.name);
    std::string out;
    for (const std::string& one : all) out += (out.empty() ? "" : sayText("、")) + one;
    return out;
}

// ---- 删除 ----

// 返回需要告诉用户的，没有时为空
std::string removeOne(const Tree& t, const std::vector<Tree>& all, const std::string& under, bool discard, const Closing& closing) {
    // 只等即将关闭的终端里的程序，别的程序不会自己结束
    const Closing nobody{Json::object()};
    const auto use = [&](const Closing& ignored) { return useOf(t, programs(), ignored); };
    const auto end = std::chrono::steady_clock::now() + kWaitLimit;
    while (use(closing).programs.empty() && !use(nobody).programs.empty() && std::chrono::steady_clock::now() < end)
        std::this_thread::sleep_for(50ms);
    const Use left = use(nobody);
    if (!left.programs.empty()) throw Failure("in_use", say("{} 还在使用它", namesOf(left.programs)));
    if (!left.lock.empty()) throw Failure("locked", say("它已经锁住：{}", left.lock));

    // 检查以后可能又有了变化，没有得到同意的不能丢
    if (!discard && !t.gone && changesIn(t.path) > 0) throw Failure("changed", say("其中有还没有提交的改动"));
    Strings others;
    for (const Tree& o : all)
        if (o.path != t.path && !o.commit.empty()) others.push_back(o.commit);
    if (!discard && t.branch.empty() && onlyIn(t.project, t.commit, {}, others) > 0)
        throw Failure("changed", say("其中有不在任何分支上的提交"));
    if (!discard && unpushedIn(t.path) > 0) throw Failure("changed", say("其中的子模块有还没有推送的提交"));

    const Maker maker = makerOf(t, under);
    if (t.lock) git(t.project, {"worktree", "unlock", t.path});
    // 已经检查过，--force 只是为了其中有子模块的情况
    if (const Result r = git(t.project, {"worktree", "remove", "--force", t.path}); r.code != 0) throw Failure("failed", reason(r));
    std::error_code ec;
    if (maker.by == "cerdr") fs::remove(fs::path(t.path).parent_path(), ec);  // 空了才会删掉

    if (t.branch.empty() || maker.branch != t.branch) return {};  // 只删除一起新建的分支
    if (const int commits = onlyIn(t.project, "refs/heads/" + t.branch, {t.branch}, others); commits > 0)
        return say("worktree 已删除。分支 {} 有 {} 个提交还没有合并，所以保留了这个分支", t.branch, commits);
    if (const Result r = git(t.project, {"branch", "-D", t.branch}); r.code != 0) return say("worktree 已删除，但没有删除分支 {}：{}", t.branch, reason(r));
    return {};
}

// 按项目分开
std::map<std::string, std::vector<Json>> byProject(const Json& worktrees) {
    std::map<std::string, std::vector<Json>> out;
    for (const Json& w : worktrees)
        if (w.is_object()) out[text(w, "project")].push_back(w);
    return out;
}

Json describe(std::vector<Tree> wanted, const std::vector<Tree>& all, const std::string& under, const Closing& closing) {
    const std::vector<Program> running = programs();
    std::vector<Use> uses;
    std::vector<std::future<std::size_t>> changes;
    Strings leaving, others;  // 可能一起删除的分支；其余的 worktree 停在的提交
    for (const Tree& t : wanted) {
        uses.push_back(useOf(t, running, closing));
        const bool removable = uses.back().programs.empty() && uses.back().lock.empty();
        if (!removable) others.push_back(t.commit);
        else if (!t.branch.empty()) leaving.push_back(t.branch);
        changes.push_back(std::async(std::launch::async, [t] {
            static std::counting_semaphore<> room(6);  // 可能有很多个，不同时检查全部
            if (t.gone) return std::size_t{0};
            room.acquire();
            const std::unique_ptr<void, void (*)(void*)> leave(&room, [](void*) { room.release(); });
            return changesIn(t.path);
        }));
    }
    for (const Tree& t : all)
        if (std::ranges::find(wanted, t.path, &Tree::path) == wanted.end() && !t.commit.empty()) others.push_back(t.commit);
    Json out = Json::array();
    for (std::size_t i = 0; i < wanted.size(); ++i) {
        const Tree& t = wanted[i];
        const Maker maker = makerOf(t, under);
        const std::size_t changed = changes[i].get();
        const int commits = onlyIn(t.project, t.commit, leaving, others), inside = unpushedIn(t.path);
        const bool removable = uses[i].programs.empty() && uses[i].lock.empty();
        out.push_back({{"path", t.path}, {"project", t.project}, {"branch", t.branch}, {"by", maker.by}, {"changes", changed},
                       {"commits", commits}, {"submodules", inside}, {"users", uses[i].programs}, {"locked", uses[i].lock}, {"gone", t.gone}, {"removable", removable},
                       {"suggested", removable && !maker.by.empty() && changed == 0 && commits == 0 && inside == 0}});
    }
    return out;
}

}  // namespace

void markOwn(const std::string& path, const std::string& branch) {
    if (const fs::path record = recordOf(path); !record.empty()) writeText((record / kOwn).string(), branch);
}

Json listWorktrees(const std::string& folder, const Json& p) {
    const Closing closing(p);
    const std::string under = text(p, "under");
    Json out = Json::array();
    if (!p.contains("worktrees")) {
        const GitPlace place = placeOf(folder);
        if (place.repo.empty()) throw Failure("no_repo", say("这个目录不在 git 仓库中"));
        const std::vector<Tree> all = treesOf(place.project);
        if (!all.empty()) out = describe({all.begin() + 1, all.end()}, all, under, closing);
        return {{"project", place.project}, {"worktrees", out}};
    }
    for (const auto& [project, asked] : byProject(p["worktrees"])) {
        std::error_code ec;
        if (!fs::is_directory(project, ec)) continue;
        const std::vector<Tree> all = treesOf(project);
        std::vector<Tree> wanted;
        for (std::size_t i = 1; i < all.size(); ++i)
            if (std::ranges::any_of(asked, [&](const Json& a) { return text(a, "path") == all[i].path; })) wanted.push_back(all[i]);
        for (Json& one : describe(std::move(wanted), all, under, closing)) out.push_back(std::move(one));
    }
    return {{"worktrees", out}};
}

Json removeWorktrees(const Json& p) {
    const Closing closing(p);
    Json removed = Json::array();
    std::string note;
    for (const auto& [project, asked] : byProject(p.value("worktrees", Json::array())))
        for (const Json& a : asked) {
            const std::string path = text(a, "path");
            std::string told;
            try {
                std::error_code ec;
                if (!fs::is_directory(project, ec)) throw Failure("no_folder", say("没有这个目录：{}", project));
                // 每次重新读取：前一个删除以后，只在它的分支上的提交就没有别的地方了
                const std::vector<Tree> all = treesOf(project);
                const auto t = std::ranges::find(all, path, &Tree::path);
                if (t == all.end() || t == all.begin()) throw Failure("unknown", say("git 的记录中没有它"));
                told = removeOne(*t, all, text(p, "under"), flag(a, "discard"), closing);
                removed.push_back(path);
            } catch (const std::exception& e) {
                told = say("没有删除 {}：{}", fs::path(path).filename().string(), e.what());
            }
            if (!told.empty()) note += (note.empty() ? "" : sayText("；")) + told;
        }
    return {{"removed", removed}, {"note", note}};
}

}  // namespace cerdr
