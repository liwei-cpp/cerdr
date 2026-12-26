// 不能让主循环等待的工作，例如读写用户的文件，它们可能在没有响应的网络盘上。
#pragma once
#include <uv.h>

#include <deque>
#include <functional>

namespace cerdr {

// 在工作线程中运行 work，然后在主循环中运行 then
void inBackground(uv_loop_t* loop, std::function<void()> work, std::function<void()> then);

// 依次进行的工作：前一件调用 done 以后，才开始下一件
class Turns {
public:
    using Done = std::function<void()>;
    void add(std::function<void(Done)> step);

private:
    void next();
    std::deque<std::function<void(Done)>> steps_;
    bool busy_ = false;
};

}  // namespace cerdr
