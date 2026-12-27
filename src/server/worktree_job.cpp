#include "server/worktree_job.h"

#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <vector>

#include "common/git_place.h"
#include "common/paths.h"
#include "server/json.h"
#include "server/text_file.h"

namespace fs = std::filesystem;

namespace cerdr {
namespace {

using Strings = std::vector<std::string>;

struct Failure : std::runtime_error {
    std::string code;
    Failure(std::string c, const std::string& m) : std::runtime_error(m), code(std::move(c)) {}
};

// ---- 运行命令 ----

struct Result {
    int code = 0;
    std::string out, err;
};

Result run(const Strings& argv, const std::string& folder) {
    using File = std::unique_ptr<std::FILE, int (*)(std::FILE*)>;
    std::array<File, 2> files{File(std::tmpfile(), std::fclose), File(std::tmpfile(), std::fclose)};
    if (!files[0] || !files[1]) throw Failure("failed", "无法建立临时文件");
    std::vector<char*> args;
    for (const auto& a : argv) args.push_back(const_cast<char*>(a.c_str()));
    args.push_back(nullptr);
    const pid_t pid = ::fork();
    if (pid < 0) throw Failure("failed", "无法运行 " + argv[0]);
    if (pid == 0) {
        ::dup2(::fileno(files[0].get()), 1);
        ::dup2(::fileno(files[1].get()), 2);
        if (::chdir(folder.c_str()) == 0) ::execvp(args[0], args.data());
        ::_exit(127);
    }
    int status = 0;
    ::waitpid(pid, &status, 0);
    const auto all = [](std::FILE* f) {
        std::string text;
        std::rewind(f);
        char part[65536];
        for (std::size_t n; (n = std::fread(part, 1, sizeof part, f)) > 0;) text.append(part, n);
        return text;
    };
    return {WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status), all(files[0].get()), all(files[1].get())};
}

// 不加锁，不妨碍 agent 同时使用 git
Result git(const std::string& folder, Strings args) {
    args.insert(args.begin(), {"git", "--no-optional-locks"});
    Result r = run(args, folder);
    if (r.code == 127) throw Failure("no_git", "没有找到 git 命令");
    return r;
}

Strings split(const std::string& text, char by) {
    Strings out;
    std::istringstream in(text);
    for (std::string one; std::getline(in, one, by);)
        if (!one.empty()) out.push_back(one);
    return out;
}

// git 说明的原因，去掉开头的 fatal: 等
std::string reason(const Result& r) {
    const Strings lines = split(r.err, '\n');
    const auto fatal = std::ranges::find_if(lines, [](const std::string& l) { return l.starts_with("fatal: ") || l.starts_with("error: "); });
    if (fatal != lines.end()) return fatal->substr(7);
    return lines.empty() ? "退出码 " + std::to_string(r.code) : lines.back();
}

GitPlace placeOf(const std::string& folder) {
    std::error_code ec;
    if (!fs::is_directory(folder, ec)) throw Failure("no_folder", "没有这个目录：" + folder);
    return gitPlace(folder);
}

// ---- 查看 ----

Json look(const std::string& folder) {
    const GitPlace place = placeOf(folder);
    if (place.repo.empty()) return {{"repo", ""}, {"branch", ""}, {"project", ""}, {"changes", 0}};
    const Result r = git(place.repo, {"status", "--porcelain"});
    return {{"repo", place.repo}, {"branch", place.branch}, {"project", place.project}, {"changes", split(r.out, '\n').size()}};
}

// ---- 名称和位置 ----

// work-1、work-2……，比现在有的都大
std::string freeName(const std::string& repo, const fs::path& folder) {
    Strings names;
    for (const std::string& ref : split(git(repo, {"for-each-ref", "--format=%(refname)", "refs/heads", "refs/remotes"}).out, '\n'))
        names.push_back(ref.substr(ref.find_last_of('/') + 1));
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(folder, ec)) names.push_back(e.path().filename().string());
    int last = 0;
    for (const std::string& n : names) {
        const std::string number = n.starts_with("work-") ? n.substr(5) : "";
        if (!number.empty() && number.size() < 7 && std::ranges::all_of(number, [](char c) { return c >= '0' && c <= '9'; }))
            last = std::max(last, std::stoi(number));
    }
    return "work-" + std::to_string(last + 1);
}

fs::path freePath(const fs::path& folder, std::string name) {
    std::ranges::replace(name, '/', '-');
    std::error_code ec;
    fs::path path = folder / name;
    for (int i = 2; fs::exists(fs::symlink_status(path, ec)); ++i) path = folder / (name + "-" + std::to_string(i));
    return path;
}

// 正在使用这个分支的 worktree，没有时为空
std::string userOf(const std::string& repo, const std::string& branch) {
    std::string path;
    for (const std::string& line : split(git(repo, {"worktree", "list", "--porcelain"}).out, '\n')) {
        if (line.starts_with("worktree ")) path = line.substr(9);
        if (line == "branch refs/heads/" + branch) return path;
    }
    return {};
}

// 在哪里有这个分支：本地的，或者恰好一个远程仓库的。其它情况都要新建
bool exists(const std::string& repo, const std::string& branch) {
    if (git(repo, {"show-ref", "--verify", "--quiet", "refs/heads/" + branch}).code == 0) return true;
    std::size_t found = 0;
    for (const std::string& ref : split(git(repo, {"for-each-ref", "--format=%(refname:lstrip=3)", "refs/remotes"}).out, '\n'))
        found += ref == branch;
    return found == 1;
}

// ---- 复制 git 不管的文件 ----

constexpr const char* kInclude = ".worktreeinclude";

Strings patternsOf(const std::string& repo) {
    Strings out;
    for (std::string line : split(readText(repo + "/" + kInclude).value_or(""), '\n')) {
        while (!line.empty() && (line.back() == ' ' || line.back() == '\r' || line.back() == '\t') &&
               !(line.size() > 1 && line[line.size() - 2] == '\\'))
            line.pop_back();
        if (!line.empty() && line[0] != '#') out.push_back(line);
    }
    return out;
}

Strings others(const std::string& repo, Strings how) {
    how.insert(how.begin(), {"ls-files", "-z", "--others", "--directory"});
    return split(git(repo, how).out, '\0');
}

// 符合这些写法、git 没有管理的内容。目录以 / 结尾，其中的文件不再列出
Strings matching(const std::string& repo, Strings how) {
    how.push_back("--ignored");
    return others(repo, how);
}

// 能找到整个被忽略的目录里面的写法。不带目录的（.env、**/x）不进去找，否则会从 node_modules 之类的
// 目录里找出很多。**/a/x 在路径中有 a 的目录里仍然有效，换成从那里开始的写法。与 Claude Code 相同
Strings reaching(const Strings& patterns, const Strings& ignored) {
    Strings out;
    for (const std::string& p : patterns) {
        const bool negative = p[0] == '!';
        const std::string body = p.substr(negative || p[0] == '/' ? 1 : 0);
        const auto slash = body.find('/');
        if (slash == std::string::npos || slash + 1 == body.size()) {
            if (negative) out.push_back(p);
        } else if (!body.starts_with("**/")) {
            out.push_back(p);
        } else if (const auto next = body.find('/', 3); next != std::string::npos && next + 1 < body.size()) {
            const std::string first = "/" + body.substr(3, next - 3) + "/";
            for (const std::string& dir : ignored)
                if (const auto at = ("/" + dir).find(first); at != std::string::npos)
                    out.push_back((negative ? "!/" : "/") + dir.substr(0, at) + body.substr(3));
        }
    }
    return out;
}

// 需要复制的内容，路径相对于 repo
Strings toCopy(const std::string& repo) {
    const Strings patterns = patternsOf(repo);
    if (patterns.empty()) return {};
    const Strings ignored = matching(repo, {"--exclude-standard"});
    const auto inside = [](const std::string& path, const Strings& all) {
        return std::ranges::any_of(all, [&](const std::string& d) { return d.ends_with('/') && path.size() > d.size() && path.starts_with(d); });
    };
    const std::string listed = std::string("--exclude-from=") + kInclude;
    Strings wanted = matching(repo, {listed});
    // 目录里的文件恰好全部符合时，git 也会列出这个目录。只留下本身符合的，它们不会出现在不符合的里面
    const Strings rest = others(repo, {listed});
    std::erase_if(wanted, [&](const std::string& w) { return w.ends_with('/') && std::ranges::find(rest, w) != rest.end(); });
    std::set<std::string> out;
    for (const std::string& i : ignored)
        if (std::ranges::find(wanted, i) != wanted.end() || inside(i, wanted)) out.insert(i);
    Strings how;
    for (const std::string& p : reaching(patterns, ignored)) how.push_back("--exclude=" + p);
    if (const Strings whole(out.begin(), out.end()); !how.empty())
        for (const std::string& w : matching(repo, how))
            if (inside(w, ignored) && !inside(w, whole)) out.insert(w);
    return {out.begin(), out.end()};
}

// 返回没有复制成功的原因
std::string copyInto(const std::string& repo, const std::string& path) {
    const Strings all = toCopy(repo);
    for (std::size_t from = 0; from < all.size(); from += 500) {  // 命令的长度有限
        // 文件系统支持时只复制记录，不占用空间
        Strings args{"cp", "-a", "--reflink=auto", "--parents", "--"};
        for (std::size_t i = from; i < std::min(all.size(), from + 500); ++i)
            args.push_back("./" + (all[i].ends_with('/') ? all[i].substr(0, all[i].size() - 1) : all[i]));
        args.push_back(path);
        if (const Result r = run(args, repo); r.code != 0) return reason(r);
    }
    return {};
}

// ---- 新建 ----

Json create(const std::string& folder, std::string branch, const std::string& under) {
    const GitPlace place = placeOf(folder);
    if (place.repo.empty()) throw Failure("no_repo", "这个目录不在 git 仓库中，不能新建 worktree");
    if (git(place.repo, {"rev-parse", "--verify", "--quiet", "HEAD"}).code != 0)
        throw Failure("no_commit", "这个仓库还没有提交，不能新建 worktree");
    fs::path parent = fs::path(under) / fs::path(place.project).filename();
    if (branch.empty()) branch = freeName(place.repo, parent);
    if (git(place.repo, {"check-ref-format", "refs/heads/" + branch}).code != 0 || branch[0] == '-')
        throw Failure("bad_branch", "“" + branch + "”不能用作分支名");
    if (const std::string user = userOf(place.repo, branch); !user.empty())
        throw Failure("branch_in_use", "分支 " + branch + " 已经在 " + user + " 中使用");

    std::error_code ec;
    fs::create_directories(parent, ec);
    if (ec) throw Failure("failed", "无法建立目录 " + parent.string() + "：" + ec.message());
    parent = fs::canonical(parent);  // 与终端报告的目录一致，记录时才不会当成两个
    const std::string path = freePath(parent, branch).string();
    const Result r = git(place.repo, exists(place.repo, branch) ? Strings{"worktree", "add", path, branch}
                                                               : Strings{"worktree", "add", "-b", branch, path, "HEAD"});
    if (r.code != 0) throw Failure("failed", "没有新建 worktree：" + reason(r));

    const std::string problem = copyInto(place.repo, path);
    // 原来在子目录中时，进入同一个子目录
    const fs::path inside = fs::path(folder).lexically_relative(place.repo);
    const fs::path inner = fs::path(path) / inside;
    return {{"path", path}, {"folder", inside != "." && fs::is_directory(inner, ec) ? inner.string() : path}, {"branch", branch}, {"project", place.project},
            {"note", problem.empty() ? "" : std::string(kInclude) + " 中列出的文件没有全部复制：" + problem}};
}

}  // namespace

int worktreeJob(const std::string& given) {
    // 后台程序可能是从 git 的 hook 等地方启动的
    for (const char* k : {"GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE", "GIT_COMMON_DIR"}) ::unsetenv(k);
    Json answer;
    try {
        const Json p = Json::parse(given);
        const std::string folder = (fs::path(expandHome(text(p, "folder"))) / "").lexically_normal().parent_path().string();
        answer["ok"] = text(p, "do") == "create" ? create(folder, text(p, "branch"), text(p, "under")) : look(folder);
    } catch (const Failure& e) {
        answer["err"] = {{"code", e.code}, {"message", e.what()}};
    } catch (const std::exception& e) {
        answer["err"] = {{"code", "failed"}, {"message", e.what()}};
    }
    std::printf("%s\n", answer.dump(-1, ' ', false, Json::error_handler_t::replace).c_str());
    return 0;
}

}  // namespace cerdr
