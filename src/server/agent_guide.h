// 供编程 agent 阅读的说明，告诉它什么时候、怎样使用 cerdr 的功能。目前支持 Claude Code 的 skill。
//
// 功能的描述会成为给 agent 的指示，而 mod 可能由别人编写，因此只写入用户看过并同意的描述。
// 有新的功能时由窗口询问用户；卸载 mod 后自动去掉它的功能。用户自己修改过的文件不会被覆盖。
#pragma once
#include <uv.h>

#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "server/catalog.h"
#include "server/hub.h"

namespace cerdr {

class AgentGuide {
public:
    // agentDir 是 Claude Code 的设置目录，不存在时表示没有安装
    AgentGuide(uv_loop_t* loop, Hub& hub, Catalog& catalog, std::string agentDir, std::string stateFile);

private:
    struct Function {
        std::string id, title, description, mod, example;
        std::string text() const { return title + '\n' + description; }  // 用户同意的内容
    };
    using Step = std::function<void()>;

    std::vector<Function> functions() const;
    std::string wanted() const;  // 文件应有的内容，不需要文件时为空
    std::string revision() const;
    bool agreed(const Function& f, const char* list) const;
    void answer(const Request& r);
    void check(Step done);
    void decide(Step done);
    void write(const std::string& content, std::function<void(const std::string& error)> done);
    void inTurn(std::function<void(Step done)> step);
    void next();
    void background(Step work, Step then);
    void saveState() const;
    void announce();
    Json describe() const;

    uv_loop_t* loop_;
    Hub& hub_;
    Catalog& catalog_;
    const std::string agentDir_, file_, stateFile_;
    // approved 和 declined：功能 → 用户看过的内容；never：不再询问；written：写入的内容；
    // kept：用户决定保留自己修改过的文件时，应有的内容
    Json state_;
    Json announced_;
    bool installed_ = false, ask_ = false;       // agent 是否安装；是否需要询问用户
    std::optional<std::string> current_;         // 文件现在的内容，没有文件时为空
    std::deque<std::function<void(Step)>> steps_;  // 读写文件依次进行
    bool busy_ = false;
};

}  // namespace cerdr
