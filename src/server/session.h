// 一个终端：其中的程序、内容、状态，以及正在显示它的窗口。
#pragma once
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>

#include "common/address.h"
#include "server/files.h"
#include "server/hub.h"
#include "server/pty.h"
#include "server/status.h"
#include "server/terminal.h"
#include "server/uv_handle.h"

namespace cerdr {

class Session {
public:
    struct Options {
        PtySpec program;
        TerminalSize size;
        TerminalColors colors;
        std::string command, name;  // 显示用的命令；用户起的名字
        bool keepOnFailure = false;  // 出错退出时保留画面，供用户查看原因
        // 以下用于重启后恢复
        std::string intro;         // 一开始就显示的文字
        std::string first;         // shell 准备好以后，替用户在 shell 里输入的一行
        Json resume;               // 原来的恢复方法，程序再次报告之前仍然有效
        bool interrupted = false;  // 上次停止时没有做完
    };
    // 启动有了结果时调用一次，error 为空表示成功。失败后调用者应当删除这个对象
    using Started = std::function<void(const std::string& error)>;

    Session(uv_loop_t* loop, Hub& hub, Files& files, TermAddr addr, Options options, Started started);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    const TermAddr& addr() const { return addr_; }
    pid_t pid() const { return pty_.pid; }
    bool starting() const { return static_cast<bool>(started_); }
    bool ended() const { return exitCode_.has_value(); }
    int exitCode() const { return exitCode_.value_or(0); }
    Json describe() const;
    bool attended(std::uint64_t ms) const { return !focused_.empty() && operatedAt_ && now() - operatedAt_ < ms; }
    std::string selectedText() { return terminal_->selectedText(); }
    std::string allText() { return terminal_->allText(); }

    void attach(Connection& c, const Json& size, bool focused);
    void detach(const Connection& c);
    void drained(Connection& c);  // 窗口接收完了积压的数据
    void showNow(Connection& c);  // 不等下一帧，立即发送画面
    void input(Connection& c, const std::string& type, const Json& m);
    void rename(const std::string& name);
    void setResume(pid_t program, Json how);  // 其中的程序说明怎样恢复它
    // 同一个程序说明它使用的模型和上下文。不是说明了怎样恢复的那个程序时返回 false
    bool setAgent(pid_t program, Json about);

    void close();
    void signal(int number);
    void tick();
    void setGit(const std::string& folder, const GitPlace& git);
    void setColors(const TerminalColors& colors);
    void publish();  // 终端信息有变化时通知所有窗口

    // 子进程已经退出。返回是否保留画面；启动失败时返回空，started 已经得到通知
    std::optional<bool> processExited(int code);

private:
    struct Viewer {
        TerminalSize size;
        std::uint64_t version = 0, headVersion = 0;
        bool full = true, behind = false;
    };
    struct Notice {
        std::string text;
        std::uint64_t at;
    };

    std::uint64_t now() const { return uv_now(loop_); }
    Terminal::Events terminalEvents();
    bool resolveStart(const std::string& error);
    void reported(StatusReport report);
    void noticed(std::string text);
    void setFocus(const Connection& c, bool focused);
    void updateProgram();
    void typeFirst();
    void userTyped();
    void checkResume();
    void useSizeOf(const Connection& c);
    void toProgram(std::string_view data);
    void flushProgram();
    void updatePoll();
    void onIo(int events);
    void schedule();
    void flush();
    void sendScreen(Connection& c, Viewer& v);
    void sendScreens();

    uv_loop_t* loop_;
    Hub& hub_;
    Files& files_;
    const TermAddr addr_;
    const Options options_;
    Started started_;  // 仍在启动时有值
    const std::uint64_t createdAt_;

    Pty pty_;
    std::unique_ptr<Terminal> terminal_;
    Handle<uv_poll_t> startPoll_, poll_;
    Handle<uv_timer_t> frameTimer_;
    std::string outgoing_;  // 等待写给程序的数据
    std::uint64_t lastFlush_ = 0, heldSince_ = 0;
    bool eof_ = false, infoChanged_ = false;
    std::map<std::uint64_t, Viewer> viewers_;
    std::set<std::uint64_t> focused_;  // 用户正在其中查看此终端的窗口
    std::uint64_t operatedAt_ = 0;     // 用户上一次在这个终端里操作的时间

    std::string name_, folder_;  // folder_ 是前台程序所在的目录
    GitPlace git_;
    StatusBook status_;
    bool speaksStatus_ = false;  // 程序会主动报告状态，不再参考响铃等间接信号
    pid_t reporter_ = 0;         // 报告状态的进程组
    pid_t front_ = 0;            // 前台的进程组
    std::optional<std::string> program_;  // 前台程序的名称，停在命令提示符时没有
    Json resume_;                   // 重启后怎样继续，没有时为空
    pid_t resumer_ = 0;             // 说明的程序，恢复以后还没有再次说明时为 0
    Json agent_;                    // 它使用的模型和上下文，没有说明时为空
    std::string first_;             // 还没有替用户输入的
    std::uint64_t outputAt_ = 0;    // 程序上一次输出的时间
    Handle<uv_timer_t> firstTimer_;
    bool interrupted_ = false;
    std::optional<Notice> notice_;  // 用户还没有看到的通知
    std::optional<int> exitCode_;   // 有值表示程序已结束，只保留画面
    std::uint64_t closingAt_ = 0;
    Json published_;
};

// 消息中的窗口尺寸，没有给出的部分使用 fallback
TerminalSize sizeFrom(const Json& m, TerminalSize fallback);

}  // namespace cerdr
