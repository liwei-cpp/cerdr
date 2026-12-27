// 防止 mod 使窗口反复崩溃：窗口打开时会恢复上次的面板，出错的 mod 可能让它一打开就再次崩溃。
// 规则见 docs/mod-design.md 第 4 节“防止反复崩溃”。
//
// 窗口加载用户安装的 mod 之前和之后各通知一次，正常关闭时也通知。没有通知就断开，就是意外退出。
// 记录放在后台，因为窗口崩溃时它还在。
#pragma once
#include <uv.h>

#include <map>
#include <string>

#include "server/catalog.h"
#include "server/hub.h"

namespace cerdr {

class Crashes {
public:
    Crashes(uv_loop_t* loop, Hub& hub, const Catalog& catalog, std::string stateFile);

private:
    // 一个窗口中加载过的 mod。不必记下版本：文件更新后会再次加载
    struct Window {
        std::string loading;                           // 正在加载的，没有时为空
        std::map<std::string, std::uint64_t> loaded;  // 加载完成的时间
    };
    struct Count {
        std::string revision;
        int times = 0;  // 连续几次
    };
    void closed(const Window& w);
    void disable(const std::string& mod);
    std::string revision(const std::string& mod) const;
    void save() const;

    uv_loop_t* loop_;
    Hub& hub_;
    const Catalog& catalog_;
    const std::string stateFile_;
    std::map<std::uint64_t, Window> windows_;  // 按连接
    std::map<std::string, Count> counts_;
};

}  // namespace cerdr
