#include "server/git_branch.h"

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

}  // namespace

std::string gitBranch(const std::string& folder) {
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
        if (type == fs::file_type::regular || type == fs::file_type::directory) {
            const std::string head = firstLine(git / "HEAD");
            if (head.starts_with("ref: refs/heads/")) return head.substr(16);
            return head.starts_with("ref: ") ? head.substr(5) : head.substr(0, 7);
        }
        if (dir == dir.parent_path()) return {};
    }
}

}  // namespace cerdr
