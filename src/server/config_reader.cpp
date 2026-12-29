#include "server/config_reader.h"

#include <sys/stat.h>

#include <algorithm>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace cerdr {
namespace {
constexpr std::size_t kMaxFiles = 2000;  // 一个目录中最多查看的文件数
}

Json readJson(const fs::path& file) {
    std::ifstream in(file);
    if (!in) throw FormatError("无法读取");
    std::stringstream s;
    s << in.rdbuf();
    try {
        // 允许注释，方便用户在设置中做说明
        return Json::parse(s.str(), nullptr, true, true);
    } catch (const Json::parse_error& e) {
        const std::string before = s.str().substr(0, e.byte);
        throw FormatError("第 " + std::to_string(1 + std::ranges::count(before, '\n')) + " 行附近有语法错误");
    }
}

std::string required(const Json& j, const char* key) {
    const std::string v = text(j, key);
    if (v.empty()) throw FormatError(std::string("缺少 ") + key);
    return v;
}

std::vector<fs::path> ConfigReader::list(const fs::path& dir) {
    std::error_code ec;
    std::vector<fs::path> found;
    for (const auto& e : fs::directory_iterator(dir, ec))
        if (!e.path().filename().string().starts_with('.')) found.push_back(e.path());
    watch(dir);
    std::ranges::sort(found);
    return found;
}

Json ConfigReader::known(ConfigFile kind, const fs::path& file, const Json& given, const std::string& where) {
    if (!given.is_object()) throw FormatError("应为一个对象");
    std::vector<std::string> problems;
    Json j = knownFields(kind, given, problems);
    for (const std::string& p : problems) problem(file, where + p);
    return j;
}

void ConfigReader::problem(const fs::path& file, const std::string& what) {
    out_.problems.push_back(file.string() + "：" + what);
}

void ConfigReader::watch(const fs::path& dir) {
    struct stat st{};
    if (::stat(dir.c_str(), &st) == 0) out_.folders.push_back({dir.string(), st.st_ino});
}

std::string ConfigReader::watchTree(const fs::path& dir) {
    std::error_code ec;
    const fs::path real = fs::canonical(dir, ec);  // 安装的 mod 可以是链接
    watch(real);
    std::vector<std::string> files;
    auto it = fs::recursive_directory_iterator(real, ec);
    for (; !ec && it != fs::recursive_directory_iterator() && files.size() < kMaxFiles; it.increment(ec)) {
        if (it->path().filename().string().starts_with('.')) {
            it.disable_recursion_pending();
            continue;
        }
        struct stat st{};
        if (::stat(it->path().c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode))
            watch(it->path());
        else
            files.push_back(it->path().string() + '|' + std::to_string(st.st_size) + '|' +
                            std::to_string(st.st_mtim.tv_sec) + '.' + std::to_string(st.st_mtim.tv_nsec));
    }
    std::ranges::sort(files);
    std::string all;
    for (const auto& f : files) all += f + '\n';
    return std::to_string(std::hash<std::string>{}(all));
}

}  // namespace cerdr
