#include "server/text_file.h"

#include <filesystem>
#include <fstream>
#include <sstream>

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

std::string writeText(const std::string& path, const std::string& content) {
    std::error_code ec;
    fs::path file = path;
    if (const fs::path real = fs::canonical(file, ec); !ec) file = real;
    fs::create_directories(file.parent_path(), ec);
    const fs::path temporary = file.string() + ".new";
    std::ofstream out(temporary, std::ios::binary);
    out << content;
    out.close();
    if (const auto old = fs::status(file, ec); fs::exists(old)) fs::permissions(temporary, old.permissions(), ec);
    ec.clear();
    if (out) fs::rename(temporary, file, ec);
    if (out && !ec) return {};
    const std::string reason = ec ? "：" + ec.message() : "";
    fs::remove(temporary, ec);
    return "无法写入 " + path + reason;
}

}  // namespace cerdr
