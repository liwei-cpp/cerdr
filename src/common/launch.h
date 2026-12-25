#pragma once
#include <string>

namespace cerdr {

// 连接指定目录的 server，返回套接字；没有运行时返回 -1
int connectServer(const std::string& dir);
// 连接 server，没有运行时先在后台启动。失败时抛出 std::runtime_error
int connectOrStartServer(const std::string& dir);

}  // namespace cerdr
