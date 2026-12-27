// 运行 git 并等它结束。只用在单独的进程中（worktree_job），不能在主循环里使用。
#pragma once
#include <stdexcept>
#include <string>
#include <vector>

#include "common/git_place.h"

namespace cerdr {

using Strings = std::vector<std::string>;

// 可以告诉用户的原因，code 供程序判断
struct Failure : std::runtime_error {
    std::string code;
    Failure(std::string c, const std::string& m) : std::runtime_error(m), code(std::move(c)) {}
};

struct Result {
    int code = 0;
    std::string out, err;
};
Result run(const Strings& argv, const std::string& folder);
// 不加锁，不妨碍 agent 同时使用 git
Result git(const std::string& folder, Strings args);
std::string reason(const Result& r);  // git 说明的原因，去掉开头的 fatal: 等

Strings split(const std::string& text, char by);  // 不包括空的
GitPlace placeOf(const std::string& folder);      // 目录不存在时抛出 Failure
std::size_t changesIn(const std::string& worktree);  // 有几处还没有提交的改动

}  // namespace cerdr
