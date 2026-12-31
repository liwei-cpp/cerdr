// 替用户写 layout 和设置文件：修改一项设置，把现在的摆放保存为新的 layout。读取见 catalog_files.h。
#pragma once
#include <string>

#include "server/catalog_data.h"
#include "server/json.h"

namespace cerdr {

// 修改 settings.json 中的一项，value 为 null 时去掉它，不改动别的内容和注释。返回错误说明，成功时为空
std::string changeSetting(const CatalogDirs& dirs, const std::string& name, const Json& value);
// 把 layout 保存为用户的文件，并改用它。返回同上
std::string writeLayout(const CatalogDirs& dirs, const std::string& id, const Json& layout);

}  // namespace cerdr
