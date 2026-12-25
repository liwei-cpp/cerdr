// 读取项目目录中的内容。
//
// 目录可能在没有响应的网络盘上，因此全部在工作线程中进行，不能让主循环等待
// （docs/architecture.md 第 3 节第 8 条）。
#pragma once
#include <uv.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <map>
#include <string>

namespace cerdr {

class Files {
public:
    explicit Files(uv_loop_t* loop) : loop_(loop) {}

    // 目录所在 git 仓库的当前分支。立即返回已知的结果，需要时在后台更新
    std::string branch(const std::string& folder);
    std::function<void(const std::string& folder, const std::string& branch)> branchChanged;

private:
    struct Entry {
        std::string branch;
        std::uint64_t checked = 0, asked = 0;
        // 每个目录最多有一次读取在进行，没有响应的目录只占用一个线程
        bool pending = false;
    };
    uv_loop_t* loop_;
    std::map<std::string, Entry> branches_;
};

}  // namespace cerdr
