// 用户和 mod 能写的全部字段：mod.json、layout、settings.json、触发规则和功能定义。
// 名称、类型和默认值只在这里登记，见 docs/mod-design.md 第 2 节“参数和配置写在哪里”。
#pragma once
#include <string>
#include <vector>

#include "server/json.h"

namespace cerdr {

enum class ConfigFile { Mod, Layout, Theme, Settings, Trigger, Function, Style };

// 只留下认识的、类型正确的字段，没有写的填上默认值。其余的说明写进 problems，供用户查看。
// given 应为一个对象
Json knownFields(ConfigFile file, const Json& given, std::vector<std::string>& problems);
// known 中与 written 只差一两个字母的，可能是写错了。没有时为空
std::string nearName(const std::string& written, const std::vector<std::string>& known);

}  // namespace cerdr
