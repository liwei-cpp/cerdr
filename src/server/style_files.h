// 每个 mod 的样子：图标、选项和部件由谁决定，见 docs/mod-design.md 第 5 节“mod 的样式”。
// 移动和准备这些文件见 styles.h。
#pragma once
#include <filesystem>
#include <string>

#include "server/config_reader.h"

namespace cerdr {

// mod 的选项的定义有错误时返回说明
std::string optionsProblem(const Json& options);
// mod 的部件的定义有错误时返回说明。每个部件有 description；like 是与哪个公用控件相像，没有写的照它的样子，
// except 中的除外。controls 是公用控件的部件，mod 不能用它们的名称
std::string partsProblem(const Json& parts, const Json& controls);
// 样式中一个部件能写的内容，格式与 mod 的选项相同，path 相对于写它的文件，color 也可以是主题中颜色的名称。
// 另有 hover 和 selected：鼠标经过和选中时的样子，其中只能写 state 为真的几种
const Json& partFields();

// 填写 CatalogData 的 styles、layoutStyles 和 styleFiles，这时 mod、layout、主题和设置都已经读取。
// 依次看 mod 自己的，layout，用户为这个 layout 选用的，用户的设置，后面的优先。
// own 是用户选用的样式所在的目录，安全模式下为空；settings 是设置文件
void readStyles(ConfigReader& read, const std::filesystem::path& own, const std::filesystem::path& settings);

}  // namespace cerdr
