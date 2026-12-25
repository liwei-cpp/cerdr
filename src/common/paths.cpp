#include "common/paths.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <stdexcept>

namespace fs = std::filesystem;

namespace cerdr {

std::string runtimeDir() {
    if (const char* d = std::getenv("CERDR_DIR"); d && *d) return d;
    if (const char* d = std::getenv("XDG_RUNTIME_DIR"); d && *d) return std::string(d) + "/cerdr";
    return "/tmp/cerdr-" + std::to_string(::getuid());
}

std::string socketPath(const std::string& dir) { return dir + "/server.sock"; }

void ensurePrivateDir(const std::string& dir) {
    std::error_code ec;
    fs::create_directories(fs::path(dir).parent_path(), ec);
    if (::mkdir(dir.c_str(), 0700) != 0 && errno != EEXIST)
        throw std::runtime_error("无法创建目录 " + dir);
    struct stat st{};
    // 用 lstat，避免 /tmp 下被别人预先放置的链接误导
    if (::lstat(dir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != ::getuid())
        throw std::runtime_error(dir + " 不是当前用户的目录");
    if ((st.st_mode & 077) != 0 && ::chmod(dir.c_str(), 0700) != 0)
        throw std::runtime_error("无法限制目录权限 " + dir);
}

std::string siblingProgram(const std::string& name) {
    std::error_code ec;
    const fs::path self = fs::read_symlink("/proc/self/exe", ec);
    if (!ec) {
        const fs::path p = self.parent_path() / name;
        if (fs::exists(p, ec)) return p.string();
    }
    return name;
}

}  // namespace cerdr
