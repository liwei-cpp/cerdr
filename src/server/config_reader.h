// 读取用户和 mod 写的文件时共同的部分：解析、只留下认识的字段、记下问题和要监视的目录。
// 由 catalog_files 和 style_files 使用，在工作线程中运行。
#pragma once
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

#include "server/catalog_data.h"
#include "server/config_fields.h"
#include "server/json.h"

namespace cerdr {

// 内容不符合要求，说明给用户看
struct FormatError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

Json readJson(const std::filesystem::path& file);
// 把 j 中给人看的名称和说明换成译文，没有译文的不变
void translate(Json& j, const Json& texts);
// 必须写的文字，没有写时抛出 FormatError
std::string required(const Json& j, const char* key);

class ConfigReader {
public:
    // 内容有错误时使用 previous 中的
    ConfigReader(const CatalogData& previous, CatalogData& out) : old_(previous), out_(out) {}

    const CatalogData& old() const { return old_; }
    CatalogData& out() { return out_; }

    // dir 的 i18n 目录中的译文：原文 → 译文。language 见 common/language.h
    Json texts(const std::filesystem::path& dir, const std::string& language);
    // 目录按名称排列，结果与文件系统的顺序无关
    std::vector<std::filesystem::path> list(const std::filesystem::path& dir);
    // 只留下认识的字段，其余的告诉用户。where 说明在文件的什么地方
    Json known(ConfigFile kind, const std::filesystem::path& file, const Json& given, const std::string& where = {});
    void problem(const std::filesystem::path& file, const std::string& what);
    void watch(const std::filesystem::path& dir);
    // 记下目录中的所有文件夹，返回由文件的时间和大小算出的版本
    std::string watchTree(const std::filesystem::path& dir);

protected:
    const CatalogData& old_;
    CatalogData& out_;
};

}  // namespace cerdr
