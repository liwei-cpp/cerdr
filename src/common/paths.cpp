#include "common/paths.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <stdexcept>

#include "common/say.h"

namespace fs = std::filesystem;

namespace cerdr {
namespace {

std::string userDir(const char* own, const char* xdg, const char* fallback) {
    if (const char* d = std::getenv(own); d && *d) return d;
    if (const char* d = std::getenv(xdg); d && *d) return std::string(d) + "/cerdr";
    const char* home = std::getenv("HOME");
    return std::string(home ? home : "/") + fallback;
}

}  // namespace

std::string expandHome(const std::string& path) {
    const char* home = std::getenv("HOME");
    if (!home) return path;
    if (path.empty() || path == "~") return home;
    return path.starts_with("~/") ? home + path.substr(1) : path;
}

std::string configDir() { return userDir("CERDR_CONFIG_DIR", "XDG_CONFIG_HOME", "/.config/cerdr"); }
std::string stateDir() { return userDir("CERDR_STATE_DIR", "XDG_STATE_HOME", "/.local/state/cerdr"); }

static std::string dataDir() { return userDir("CERDR_STATE_DIR", "XDG_DATA_HOME", "/.local/share/cerdr"); }
std::string worktreesDir() { return dataDir() + "/worktrees"; }
std::string modDataDir() { return dataDir() + "/mod-data"; }

std::string claudeDir() {
    const char* d = std::getenv("CLAUDE_CONFIG_DIR");
    return d && *d ? d : expandHome("~/.claude");
}

std::string bundledDir() {
    std::error_code ec;
    return (fs::read_symlink("/proc/self/exe", ec).parent_path().parent_path() / "share/cerdr").string();
}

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
        throw std::runtime_error(say("无法创建目录 {}", dir));
    struct stat st{};
    // 用 lstat，避免 /tmp 下被别人预先放置的链接误导
    if (::lstat(dir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != ::getuid())
        throw std::runtime_error(say("{} 不是当前用户的目录", dir));
    if ((st.st_mode & 077) != 0 && ::chmod(dir.c_str(), 0700) != 0)
        throw std::runtime_error(say("无法限制目录权限 {}", dir));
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
