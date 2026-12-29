// 替用户写 layout 和设置文件：改用另一个 layout，把现在的摆放保存为新的。读取见 catalog_files.h。
#pragma once
#include <string>

#include "server/catalog_files.h"
#include "server/json.h"

namespace cerdr {

// 在 settings.json 中改用另一个 layout，不改动别的内容和注释。返回错误说明，成功时为空
std::string chooseLayout(const CatalogDirs& dirs, const std::string& id);
// 把 layout 保存为用户的文件，并改用它。返回同上
std::string writeLayout(const CatalogDirs& dirs, const std::string& id, const Json& layout);

}  // namespace cerdr
