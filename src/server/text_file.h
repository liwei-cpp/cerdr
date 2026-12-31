// 读写整个文件。可能没有响应，用户目录中的文件要在工作线程中读写。
#pragma once
#include <optional>
#include <string>
#include <string_view>

namespace cerdr {

// 没有这个文件或无法读取时为空
std::optional<std::string> readText(const std::string& path);
// 需要时建立目录。先写到旁边再换过去，因此不会留下写了一半的文件；权限不变，是链接时改它指向的文件。
// 换过去会丢掉原来的属性时（硬链接、别人的文件、单独设置的权限），或者不能在旁边建立文件时，直接写入。
// 返回错误说明，成功时为空
std::string writeText(const std::string& path, const std::string& content);
// 全部写进已经打开的文件。不成功时原因在 errno 中
bool writeAll(int fd, std::string_view content);

}  // namespace cerdr
