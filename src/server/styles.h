// 用户为正在使用的 layout 选用的样式：准备好请 AI 生成时要用的文件，把样式收起来，换回以前的。
// 只移动和准备文件，怎样读取和检查见 style_files。规则见 docs/mod-design.md 第 5 节“mod 的样式”。
#pragma once
#include <uv.h>

#include <functional>
#include <string>

#include "server/background.h"
#include "server/catalog.h"
#include "server/hub.h"

namespace cerdr {

class Styles {
public:
    Styles(uv_loop_t* loop, Hub& hub, Catalog& catalog);

private:
    void start(const Request& r);
    void check(const Request& r);
    // 请求中的 mod，不能调整时抛出 RequestError
    std::string modOf(const Json& name) const;
    // 请求中的 layout，默认是正在使用的。做样式的 agent 总是写明：做到一半时用户可能已经切换
    std::string layoutOf(const Request& r) const;
    std::string folder() const { return catalog_.dirs().config + "/styles"; }
    // 依次进行：在工作线程中运行 work，重新读取以后应答。work 失败时抛出异常
    void perform(const Request& r, std::function<void()> work, std::function<void()> done);

    uv_loop_t* loop_;
    Catalog& catalog_;
    Turns turns_;
};

}  // namespace cerdr
