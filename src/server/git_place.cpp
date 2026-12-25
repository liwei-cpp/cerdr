#include "server/git_place.h"

#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

namespace cerdr {
namespace {

std::string firstLine(const fs::path& p) {
    std::ifstream f(p);
    std::string line;
    std::getline(f, line);
    return line.substr(0, 4096);
}

std::string branchOf(const fs::path& git) {
    const std::string head = firstLine(git / "HEAD");
    if (head.starts_with("ref: refs/heads/")) return head.substr(16);
    return head.starts_with("ref: ") ? head.substr(5) : head.substr(0, 7);
}

// worktree 的 commondir 文件指向主仓库的 .git
std::string projectOf(const fs::path& dir, const fs::path& git) {
    const std::string line = firstLine(git / "commondir");
    if (line.empty()) return dir.string();
    std::error_code ec;
    const fs::path common = fs::canonical(git / line, ec);
    if (ec) return dir.string();
    const bool hidden = common.filename() == ".git" || common.filename() == ".bare";
    return (hidden ? common.parent_path() : common).string();
}

}  // namespace

GitPlace gitPlace(const std::string& folder) {
    if (!folder.starts_with('/')) return {};
    std::error_code ec;
    for (fs::path dir = folder;; dir = dir.parent_path()) {
        fs::path git = dir / ".git";
        const auto type = fs::status(git, ec).type();
        if (type == fs::file_type::regular) {  // worktree 或子模块：文件中写着真正的位置
            const std::string line = firstLine(git);
            if (!line.starts_with("gitdir: ")) return {};
            git = dir / line.substr(8);
        }
        if (type == fs::file_type::regular || type == fs::file_type::directory)
            return {dir.string(), branchOf(git), projectOf(dir, git)};
        if (dir == dir.parent_path()) return {};
    }
}

}  // namespace cerdr
