// 终端里的程序正在做什么。
//
// 内容来自程序自己的报告（OSC 7501），不猜测屏幕上的文字。
// 规则见 https://www.superlogical.com/rex/docs/build/program-status
#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace cerdr {

enum class ProgramState { Idle, Working, Done, Blocked, Error, Clear };

struct StatusReport {
    ProgramState state = ProgramState::Idle;
    std::string kind;   // 等待用户的原因：permission、question、auth，或为空
    int progress = -1;  // 0 到 100，-1 表示未知
    std::string id;     // 为空表示程序自身；"a/b" 是 "a" 的下级
    std::string app, title, message;
};

class StatusBook {
public:
    void apply(StatusReport report, std::uint64_t now);
    // 报告状态的程序已经结束：它不再工作或等待，但完成和出错要留给用户看
    void programEnded(std::uint64_t now);
    // 用户看到了这个终端
    void markSeen(std::uint64_t now);

    struct Summary {
        StatusReport report;
        std::uint64_t since;  // 进入当前状态的时间
    };
    // 一个程序可以同时报告多件事，这里给出最值得用户知道的一件
    std::optional<Summary> summary() const;

private:
    struct Record {
        StatusReport report;
        std::uint64_t updated = 0;
    };
    const Record* top() const;
    void updateSince(std::uint64_t now);

    std::map<std::string, Record> records_;
    bool ended_ = false;
    std::optional<ProgramState> state_;
    std::uint64_t since_ = 0;
};

// 去掉控制字符和会改变显示方向的不可见字符，并限制长度。
// 这些文字由终端里的程序提供，显示在终端之外时不能让它伪装成别的内容。
std::string cleanText(std::string_view utf8, std::size_t maxChars = 200);
// 去掉标题开头的转动符号，它每秒变化多次，与内容无关
std::string cleanTitle(std::string_view title);

const char* stateName(ProgramState s);

}  // namespace cerdr
