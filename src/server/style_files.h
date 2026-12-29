// 每个 mod 的样子：图标和选项由谁决定，见 docs/mod-design.md 第 5 节“mod 的样式”。
// 移动和准备这些文件见 styles.h。
#pragma once
#include <filesystem>
#include <string>

#include "server/config_reader.h"

namespace cerdr {

// mod 的选项的定义有错误时返回说明
std::string optionsProblem(const Json& options);

// 填写 CatalogData 的 styles、layoutStyles 和 styleFiles，这时 mod、layout 和设置都已经读取。
// 依次看 mod 自己的，layout，用户为这个 layout 选用的，用户的设置，后面的优先。
// own 是用户选用的样式所在的目录，安全模式下为空；settings 是设置文件
void readStyles(ConfigReader& read, const std::filesystem::path& own, const std::filesystem::path& settings);

}  // namespace cerdr
