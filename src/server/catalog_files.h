// 从文件读取功能、mod、layout、触发规则和设置，并检查格式。怎样选择和摆放由 choices 决定。
// 不涉及网络，可以在工作线程中运行。格式见 docs/mod-design.md。
#pragma once
#include <string>

#include "server/catalog_data.h"

namespace cerdr {

// 内容有错误时使用 previous 中的版本。safe 为真时只读取自带的内容。
// layout 代替设置中选用的，用来检查没有在用的
CatalogData readCatalog(const CatalogDirs& dirs, const CatalogData& previous, bool safe, const std::string& layout = {});

}  // namespace cerdr
