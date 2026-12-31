#include "server/text_file.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string_view>
#include <utility>

#include "common/say.h"

namespace fs = std::filesystem;

namespace cerdr {

std::optional<std::string> readText(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream out;
    out << in.rdbuf();
    if (in.bad() || out.bad()) return std::nullopt;
    return out.str();
}

bool writeAll(int fd, std::string_view content) {
    while (!content.empty()) {
        const ssize_t n = ::write(fd, content.data(), content.size());
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        content.remove_prefix(static_cast<std::size_t>(n));
    }
    return true;
}

namespace {

// 关闭文件，除非已经关闭
struct Descriptor {
    int fd = -1;
    ~Descriptor() { close(); }
    bool close() { return fd < 0 || ::close(std::exchange(fd, -1)) == 0; }
    bool write(std::string_view content) const { return writeAll(fd, content); }
};

// 换成另一个文件以后，会丢掉原来的一些属性：别的名字（硬链接）、所有者、单独设置的权限
bool special(const fs::path& file, const struct stat& old) {
    if (old.st_nlink > 1 || old.st_uid != ::geteuid()) return true;
    std::string names(4096, '\0');
    const ssize_t n = ::listxattr(file.c_str(), names.data(), names.size());
    if (n < 0) return errno != ENOTSUP;
    names.resize(static_cast<std::size_t>(n));
    std::istringstream all(names);
    for (std::string one; std::getline(all, one, '\0');)
        if (one != "security.selinux") return true;  // 由系统设置，新的文件也有
    return false;
}

enum class Replaced { Yes, No, Unable };  // Unable：不能在旁边建立文件，原来的没有动过

// 写到旁边再换过去
Replaced replace(const fs::path& file, const std::string& content, const struct stat* old) {
    static std::atomic<unsigned> count{0};
    const fs::path temporary =
        file.parent_path() / ("." + file.filename().string() + "." + std::to_string(::getpid()) + "-" + std::to_string(++count) + ".tmp");
    Descriptor out{::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666)};
    if (out.fd < 0) return errno == ENOSPC || errno == EDQUOT ? Replaced::No : Replaced::Unable;
    bool ok = out.write(content);
    if (ok && old) ok = (old->st_gid == ::getegid() || ::fchown(out.fd, -1, old->st_gid) == 0) && ::fchmod(out.fd, old->st_mode & 07777) == 0;
    ok = out.close() && ok && ::rename(temporary.c_str(), file.c_str()) == 0;
    const int reason = errno;
    if (!ok) ::unlink(temporary.c_str());
    errno = reason;
    return ok ? Replaced::Yes : Replaced::No;
}

// 直接写入原来的文件。先写再截断，因此空间不够时留下的比较多
bool overwrite(const fs::path& file, const std::string& content) {
    Descriptor out{::open(file.c_str(), O_WRONLY | O_CLOEXEC)};
    return out.fd >= 0 && out.write(content) && ::ftruncate(out.fd, static_cast<off_t>(content.size())) == 0 && out.close();
}

}  // namespace

std::string writeText(const std::string& path, const std::string& content) {
    std::error_code ec;
    fs::path file = path;
    if (const fs::path real = fs::canonical(file, ec); !ec) file = real;
    fs::create_directories(file.parent_path(), ec);
    struct stat old{};
    const bool exists = ::stat(file.c_str(), &old) == 0;
    if (exists && ::access(file.c_str(), W_OK) != 0) return say("无法写入 {}：{}", path, std::strerror(errno));
    const Replaced done = exists && special(file, old) ? Replaced::Unable : replace(file, content, exists ? &old : nullptr);
    if (done == Replaced::Yes || (done == Replaced::Unable && exists && overwrite(file, content))) return {};
    return say("无法写入 {}：{}", path, std::strerror(errno));
}

}  // namespace cerdr
