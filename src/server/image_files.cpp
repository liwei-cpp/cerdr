#include "server/image_files.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "common/say.h"
#include "server/hub.h"

namespace fs = std::filesystem;

namespace cerdr {
namespace {

std::optional<std::string> fromBase64(std::string_view in) {
    while (in.ends_with('=')) in.remove_suffix(1);
    std::string out;
    out.reserve(in.size() * 3 / 4);
    unsigned bits = 0;
    int count = 0;
    for (const char c : in) {
        const int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
        if (v < 0) return {};
        bits = bits << 6 | static_cast<unsigned>(v);
        if ((count += 6) >= 8) out += static_cast<char>(bits >> (count -= 8) & 0xFF);
    }
    return out;
}

[[noreturn]] void fail(const std::string& path, int reason) {
    throw RequestError("failed", say("无法保存图片 {}：{}", path, std::strerror(reason)));
}

// 建立一个还没有的文件，返回它的路径
std::string claim(const fs::path& folder, const std::string& name, const std::string& type, int& fd) {
    for (int n = 1;; ++n) {
        const std::string path = (folder / (name + (n > 1 ? "-" + std::to_string(n) : "") + "." + type)).string();
        fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
        if (fd >= 0) return path;
        if (errno != EEXIST || n > 9999) fail(path, errno);
    }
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

void saveOne(const fs::path& folder, const std::string& name, const Json& image, std::vector<std::string>& made) {
    const std::string type = text(image, "type"), from = text(image, "from");
    if (type.empty() || type.size() > 5 || !std::ranges::all_of(type, [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); }))
        throw RequestError("bad_request", say("type 应为扩展名"));
    std::optional<std::string> data;
    if (from.empty()) {
        data = fromBase64(text(image, "data"));
        if (!data || data->empty()) throw RequestError("bad_request", say("data 应为 base64"));
    } else {
        struct stat st{};
        if (!from.starts_with('/')) throw RequestError("bad_request", say("from 应为绝对路径"));
        if (::stat(from.c_str(), &st) != 0) fail(from, errno);
        if (!S_ISREG(st.st_mode)) throw RequestError("failed", say("{} 不是普通文件", from));  // 读取管道会一直等待
    }
    int fd = -1;
    const std::string path = claim(folder, name, type, fd);
    made.push_back(path);
    const bool written = !data || writeAll(fd, *data);
    int reason = errno;
    if (::close(fd) != 0 && written) fail(path, errno);
    if (!written) fail(path, reason);
    if (data) return;
    std::error_code ec;
    fs::copy_file(from, path, fs::copy_options::overwrite_existing, ec);
    if (ec) fail(path, ec.value());
}

}  // namespace

Json saveImages(const Json& p) {
    const fs::path folder = text(p, "folder");
    const Json& images = p.at("images");
    if (!folder.is_absolute()) throw RequestError("bad_request", say("folder 应为绝对路径"));
    if (!images.is_array() || images.empty()) throw RequestError("bad_request", say("images 应为数组"));
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    ::localtime_r(&now, &local);
    char name[32];
    std::strftime(name, sizeof name, "%Y%m%d-%H%M%S", &local);
    std::error_code ec;
    fs::create_directories(folder, ec);
    if (ec) fail(folder.string(), ec.value());
    std::vector<std::string> made;
    try {
        for (const Json& image : images) saveOne(folder, name, image, made);
    } catch (...) {
        for (const std::string& path : made) ::unlink(path.c_str());
        throw;
    }
    return {{"paths", made}};
}

}  // namespace cerdr
