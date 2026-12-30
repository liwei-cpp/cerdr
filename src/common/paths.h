#pragma once
#include <string>

namespace cerdr {

// 运行目录，只允许当前用户访问。可用环境变量 CERDR_DIR 指定，便于测试时隔离。
std::string runtimeDir();
std::string socketPath(const std::string& dir);
// 创建目录并检查权限，失败时抛出 std::runtime_error
void ensurePrivateDir(const std::string& dir);
// 把开头的 ~ 换成用户目录，空的路径也指用户目录
std::string expandHome(const std::string& path);
// 用户的设置、mod 等，可用 CERDR_CONFIG_DIR 指定
std::string configDir();
// cerdr 自己记录的内容，例如 mod 的安装顺序，可用 CERDR_STATE_DIR 指定
std::string stateDir();
// 其中有用户的工作，因此不与 stateDir 放在一起；指定了 CERDR_STATE_DIR 时在它里面
std::string worktreesDir();  // 默认在这里新建 git worktree
std::string modDataDir();    // mod 自己的文件，例如笔记，见 documents.h
// Claude Code 的设置目录，可能不存在
std::string claudeDir();
// 随程序提供的 mod、功能和 layout
std::string bundledDir();
// 与当前程序同目录的另一个程序，找不到时返回名称本身，由 PATH 查找
std::string siblingProgram(const std::string& name);

}  // namespace cerdr
