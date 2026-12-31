#include "server/documents.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <filesystem>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>

#include "common/git_place.h"
#include "common/paths.h"
#include "common/say.h"
#include "server/background.h"
#include "server/image_files.h"
#include "server/text_file.h"

namespace cerdr {
namespace {

constexpr off_t kMaxSize = 5 << 20;

// 内容的版本。只由内容决定，不看时间，因此改回原来的内容就不算改过
std::string versionOf(const std::string& text) {
    return std::to_string(text.size()) + "-" + std::to_string(std::hash<std::string>{}(text));
}

// 有的文件开头有这个标记。不交给 mod：它不是文字，而且窗口使用的 Qt 会丢掉它。保存时照原来的样子加上
constexpr std::string_view kBom = "\xEF\xBB\xBF";

// 是不是 UTF-8 的文字。二进制文件通常很快就会遇到 0
bool isText(const std::string& s) {
    const auto at = [&](std::size_t i) { return static_cast<unsigned char>(s[i]); };
    for (std::size_t i = 0; i < s.size();) {
        const unsigned char c = at(i);
        const int more = c == 0 ? -1 : c < 0x80 ? 0 : c < 0xC2 ? -1 : c < 0xE0 ? 1 : c < 0xF0 ? 2 : c < 0xF5 ? 3 : -1;
        if (more < 0 || i + more >= s.size()) return false;
        for (int k = 1; k <= more; ++k)
            if ((at(i + k) & 0xC0) != 0x80) return false;
        // 过长的写法、代理区和超出范围的
        if (more == 2 && ((c == 0xE0 && at(i + 1) < 0xA0) || (c == 0xED && at(i + 1) >= 0xA0))) return false;
        if (more == 3 && ((c == 0xF0 && at(i + 1) < 0x90) || (c == 0xF4 && at(i + 1) >= 0x90))) return false;
        i += 1 + more;
    }
    return true;
}

// 没有这个文件时为空
std::optional<std::string> contentOf(const std::string& path) {
    struct stat st{};
    if (::stat(path.c_str(), &st) != 0) {
        if (errno == ENOENT || errno == ENOTDIR) return {};
        throw RequestError("failed", say("无法读取 {}：{}", path, std::strerror(errno)));
    }
    // 先检查类型：读取管道会一直等待
    if (S_ISDIR(st.st_mode)) throw RequestError("not_text", say("{} 是一个目录", path));
    if (!S_ISREG(st.st_mode)) throw RequestError("not_text", say("{} 不是普通文件", path));
    if (st.st_size > kMaxSize) throw RequestError("too_big", say("{} 太大，超过了 5 MB", path));
    errno = 0;
    std::optional<std::string> text = readText(path);
    if (!text) throw RequestError("failed", errno ? say("无法读取 {}：{}", path, std::strerror(errno)) : say("无法读取 {}", path));
    return text;
}

std::string pathOf(const Json& p) {
    const std::string path = text(p, "path");
    if (!path.starts_with('/')) throw RequestError("bad_request", say("path 应为绝对路径"));
    return path;
}

Json read(const Json& p) {
    const std::string path = pathOf(p);
    std::optional<std::string> content = contentOf(path);
    if (!content) throw RequestError("no_file", say("没有这个文件：{}", path));
    if (!isText(*content)) throw RequestError("not_text", say("{} 不是 UTF-8 编码的文本文件", path));
    const std::string version = versionOf(*content);
    if (content->starts_with(kBom)) content->erase(0, kBom.size());
    return {{"text", std::move(*content)}, {"version", version}, {"writable", ::access(path.c_str(), W_OK) == 0}};
}

Json write(const Json& p) {
    const std::string path = pathOf(p), given = text(p, "version");
    std::string content = p.at("text").get<std::string>();
    if (content.size() > static_cast<std::size_t>(kMaxSize)) throw RequestError("too_big", say("内容太大，超过了 5 MB"));
    const std::optional<std::string> now = contentOf(path);
    if (!now && !given.empty()) throw RequestError("gone", say("{} 已经不在了", path));
    if (now && given != versionOf(*now)) throw RequestError("changed", given.empty() ? say("{} 已经存在", path) : say("{} 已经被改过", path));
    if (now && now->starts_with(kBom)) content.insert(0, kBom);
    if (now != content)
        if (const std::string error = writeText(path, content); !error.empty()) throw RequestError("failed", error);
    return {{"version", versionOf(content)}};
}

// path 在某个 mod 自己的目录（modFolder）中时，删除因此空了的目录。用户的目录不动
void removeEmptyFolders(const std::string& path) {
    const std::filesystem::path root = modDataDir();
    for (auto folder = std::filesystem::path(path).lexically_normal().parent_path();; folder = folder.parent_path()) {
        const auto inside = folder.lexically_relative(root);  // <mod>/<worktree>/…
        if (inside.empty() || *inside.begin() == ".." || std::distance(inside.begin(), inside.end()) < 2) return;
        if (::rmdir(folder.c_str()) != 0) return;  // 里面还有东西
    }
}

// 内容还是 version 时删除。已经没有这个文件时，version 应当为空
Json remove(const Json& p) {
    const std::string path = pathOf(p), given = text(p, "version");
    const std::optional<std::string> now = contentOf(path);
    if (!now && !given.empty()) throw RequestError("gone", say("{} 已经不在了", path));
    if (now && given != versionOf(*now)) throw RequestError("changed", say("{} 已经被改过", path));
    if (now && ::unlink(path.c_str()) != 0) throw RequestError("failed", say("无法删除 {}：{}", path, std::strerror(errno)));
    if (now) removeEmptyFolders(path);
    return Json::object();
}

// 一个 mod 在 folder 所属的 worktree 中存放自己文件的目录，不在 git 仓库中的，每个目录一个。它可能还不存在，写入时建立。
// 用目录的名字加上整个路径的 FNV-1a 编号：用户看得懂，也不会相同
Json modFolder(const Json& p) {
    const std::string mod = text(p, "mod");
    if (mod.empty() || mod.starts_with('.') || mod.contains('/')) throw RequestError("bad_request", say("mod 不正确"));
    std::filesystem::path folder = expandHome(text(p, "folder"));
    if (!folder.is_absolute()) throw RequestError("bad_request", say("folder 应为绝对路径"));
    std::error_code ec;
    if (std::filesystem::path real = std::filesystem::weakly_canonical(folder, ec); !ec) folder = std::move(real);
    if (!folder.has_filename()) folder = folder.parent_path();  // 不存在时，末尾的 / 还在
    if (const GitPlace git = gitPlace(folder.string()); !git.repo.empty()) folder = git.repo;
    std::uint32_t number = 2166136261u;
    for (const unsigned char c : folder.string()) number = (number ^ c) * 16777619u;
    const std::string name = folder.filename().string();
    return {{"folder", std::format("{}/{}/{}{:08x}", modDataDir(), mod, name.empty() || name.size() > 200 ? "" : name + "-", number)}};
}

// 每个路径是文件、目录，还是都不是（包括不存在）
Json kinds(const Json& p) {
    const Json& paths = p.at("paths");
    if (!paths.is_array()) throw RequestError("bad_request", say("paths 应为数组"));
    Json kinds = Json::array();
    for (const Json& path : paths) {
        const std::string name = path.get<std::string>();
        struct stat st{};
        const bool found = name.starts_with('/') && ::stat(name.c_str(), &st) == 0;
        kinds.push_back(!found ? "" : S_ISREG(st.st_mode) ? "file" : S_ISDIR(st.st_mode) ? "folder" : "");
    }
    return {{"kinds", std::move(kinds)}};
}

// 每个文件的时间、大小和编号，有一项变化就算变了；没有这个文件时为空。不读取内容，因此可以经常查看
Json stamps(const Json& p) {
    const Json& paths = p.at("paths");
    if (!paths.is_array()) throw RequestError("bad_request", say("paths 应为数组"));
    Json stamps = Json::array();
    for (const Json& path : paths) {
        const std::string name = path.get<std::string>();
        struct stat st{};
        if (!name.starts_with('/') || ::stat(name.c_str(), &st) != 0) {
            stamps.push_back("");
            continue;
        }
        std::string stamp;
        // 有的程序写入以后把修改时间改回去，因此也看 ctime，它不能随意修改
        for (const auto n : {static_cast<long long>(st.st_mtim.tv_sec), static_cast<long long>(st.st_mtim.tv_nsec),
                             static_cast<long long>(st.st_ctim.tv_sec), static_cast<long long>(st.st_ctim.tv_nsec),
                             static_cast<long long>(st.st_size), static_cast<long long>(st.st_ino)})
            stamp += std::to_string(n) + '-';
        stamps.push_back(stamp);
    }
    return {{"stamps", std::move(stamps)}};
}

}  // namespace

Documents::Documents(uv_loop_t* loop, Hub& hub) : loop_(loop) {
    hub.onRequest("file.read", [this](const Request& r) { run(r, read); });
    hub.onRequest("file.write", [this](const Request& r) { run(r, write); });
    hub.onRequest("file.remove", [this](const Request& r) { run(r, remove); });
    hub.onRequest("mod.folder", [this](const Request& r) { run(r, modFolder); });
    hub.onRequest("image.save", [this](const Request& r) { run(r, saveImages); });
    hub.onRequest("file.kinds", [this](const Request& r) { run(r, kinds); });
    hub.onRequest("file.stamps", [this](const Request& r) { run(r, stamps); });
}

void Documents::run(const Request& r, Json (*work)(const Json&)) {
    struct Result {
        Json ok;
        std::optional<RequestError> error;
    };
    const auto result = std::make_shared<Result>();
    inBackground(loop_, [r, work, result] {
        try {
            result->ok = work(r.params);
        } catch (const RequestError& e) {
            result->error = e;
        } catch (const std::exception& e) {
            result->error.emplace("bad_request", e.what());
        }
    }, [r, result] {
        if (result->error) r.fail(result->error->code, result->error->what());
        else r.ok(std::move(result->ok));
    });
}

}  // namespace cerdr
