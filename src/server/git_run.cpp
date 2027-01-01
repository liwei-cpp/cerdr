#include "server/git_run.h"

#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <sstream>

#include "common/say.h"

namespace fs = std::filesystem;

namespace cerdr {

Result run(const Strings& argv, const std::string& folder) {
    using File = std::unique_ptr<std::FILE, int (*)(std::FILE*)>;
    std::array<File, 2> files{File(std::tmpfile(), std::fclose), File(std::tmpfile(), std::fclose)};
    if (!files[0] || !files[1]) throw Failure("failed", say("无法建立临时文件"));
    std::vector<char*> args;
    for (const auto& a : argv) args.push_back(const_cast<char*>(a.c_str()));
    args.push_back(nullptr);
    const pid_t pid = ::fork();
    if (pid < 0) throw Failure("failed", say("无法运行 {}", argv[0]));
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

Result git(const std::string& folder, Strings args) {
    args.insert(args.begin(), {"git", "--no-optional-locks"});
    Result r = run(args, folder);
    if (r.code == 127) throw Failure("no_git", say("没有找到 git 命令"));
    return r;
}

Strings split(const std::string& text, char by) {
    Strings out;
    std::istringstream in(text);
    for (std::string one; std::getline(in, one, by);)
        if (!one.empty()) out.push_back(one);
    return out;
}

std::string reason(const Result& r) {
    const Strings lines = split(r.err, '\n');
    // 第一个错误是真正的原因，后面的是笼统的建议。git 的语言跟随系统
    for (const std::string& line : lines)
        for (const std::string_view start : {"fatal: ", "error: ", "\u81f4\u547d\u9519\u8bef\uff1a", "\u9519\u8bef\uff1a"})  // 致命错误：，错误：
            if (line.starts_with(start)) return line.substr(start.size());
    return lines.empty() ? say("退出码 {}", r.code) : lines.back();
}

GitPlace placeOf(const std::string& folder) {
    std::error_code ec;
    if (!fs::is_directory(folder, ec)) throw Failure("no_folder", say("没有这个目录：{}", folder));
    return gitPlace(folder);
}

std::size_t changesIn(const std::string& worktree) {
    const Result r = git(worktree, {"status", "--porcelain"});
    if (r.code != 0) throw Failure("failed", reason(r));
    return split(r.out, '\n').size();
}

}  // namespace cerdr
