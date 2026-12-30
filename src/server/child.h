// 启动一个不在终端里的程序时要准备的内容，命令和语言服务器使用。
#pragma once
#include <uv.h>

#include <string>
#include <vector>

#include "common/paths.h"
#include "server/pty.h"

namespace cerdr {

// 启动之前要一直留着：options 指向其中的内容
class Child {
public:
    // 由 sh 进入目录 cwd：目录没有响应时，只有这个程序在等，主循环不受影响。
    // 程序有自己的进程组，因此它启动的程序可以一起结束
    Child(const std::vector<std::string>& argv, const std::string& cwd)
        : argv_{"/bin/sh", "-c", "cd -- \"$1\" && shift && exec \"$@\"", "sh", expandHome(cwd)}, environment_(plainEnvironment()) {
        argv_.insert(argv_.end(), argv.begin(), argv.end());
        for (auto& a : argv_) args_.push_back(a.data());
        for (auto& v : environment_) env_.push_back(v.data());
        args_.push_back(nullptr);
        env_.push_back(nullptr);
        for (auto& i : io_) i.flags = UV_IGNORE;
        options.file = args_[0];
        options.args = args_.data();
        options.env = env_.data();
        options.stdio = io_;
        options.stdio_count = 3;
        options.flags = UV_PROCESS_DETACHED;
    }
    Child(const Child&) = delete;

    // 用管道连接标准输入（0）、输出（1）或者错误（2）。没有连接的不能使用
    void connect(int which, uv_pipe_t* pipe) {
        io_[which].flags = static_cast<uv_stdio_flags>(UV_CREATE_PIPE | (which == 0 ? UV_READABLE_PIPE : UV_WRITABLE_PIPE));
        io_[which].data.stream = reinterpret_cast<uv_stream_t*>(pipe);
    }

    uv_process_options_t options{};

private:
    std::vector<std::string> argv_, environment_;
    std::vector<char*> args_, env_;
    uv_stdio_container_t io_[3]{};
};

}  // namespace cerdr
