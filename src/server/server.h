// 后台主控程序：持有终端，应答窗口和命令行，并把发往其它机器的消息转交过去。
#pragma once
#include <uv.h>

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "common/address.h"
#include "server/connection.h"
#include "server/pty.h"
#include "server/terminal.h"

namespace cerdr {

struct MachineSpec {
    std::string name;
    std::vector<std::string> argv;  // 连接方式，例如 ssh box cerdr-server --stdio
};

class Server {
public:
    Server(std::string dir, std::vector<MachineSpec> machines);
    ~Server();
    // 运行直到收到停止请求。目录已被另一个 server 使用时返回 false
    bool run();

private:
    struct Attachment {
        TerminalSize size;
        std::uint64_t version = 0, headVersion = 0;
        bool full = true, behind = false;
    };
    struct Session;
    struct Machine;
    using Handler = void (Server::*)(Connection&, const Json& params, Json& result);

    void onMessage(Connection& c, Json m);
    void onClosed(Connection& c);
    void onDrained(Connection& c);
    void request(Connection& c, const Json& m);
    void input(Connection& c, const Json& m);

    void createTerm(Connection&, const Json&, Json&);
    void listTerms(Connection&, const Json&, Json&);
    void attachTerm(Connection&, const Json&, Json&);
    void detachTerm(Connection&, const Json&, Json&);
    void closeTerm(Connection&, const Json&, Json&);
    void copyTerm(Connection&, const Json&, Json&);
    void readTerm(Connection&, const Json&, Json&);
    void renameTerm(Connection&, const Json&, Json&);
    void stopServer(Connection&, const Json&, Json&);

    Session& session(const Json& params);
    Json describe(const Session& s) const;
    void publish(Session& s);  // 终端信息有变化时通知所有窗口
    void reported(Session& s, StatusReport report);
    void noticed(Session& s, std::string text);
    void setFocus(Session& s, Connection& c, bool focused);
    void tick();
    void useSizeOf(Session& s, Connection& c);
    void toProgram(Session& s, std::string_view data);
    void flushProgram(Session& s);
    void onTerminalIo(Session& s, int events);
    void updatePoll(Session& s);
    void schedule(Session& s);
    void flush(Session& s);
    void sendScreen(Session& s, Connection& c, Attachment& a);
    void broadcast(const Json& m);
    void reap();
    void finish(Session& s, int code);
    void remove(Session& s, int code);
    void signalPrograms(const Session& s, int signal);

    void connectMachine(Machine& m);
    void forward(Connection& c, Machine& m, Json message);
    void fromMachine(Machine& m, Json message);
    void machineLost(Machine& m);

    std::string dir_;
    uv_loop_t loop_{};
    uv_pipe_t listener_{};
    uv_signal_t childSignal_{}, termSignal_{}, intSignal_{};
    uv_timer_t ticker_{};
    int lockFd_ = -1;
    std::uint64_t nextTerm_ = 1, nextSerial_ = 1;
    std::string lastFocused_;  // 用户最近查看的终端，可能在其它机器上
    std::map<std::uint64_t, Connection*> clients_;
    std::map<std::string, std::unique_ptr<Session>> sessions_;
    std::map<std::string, std::unique_ptr<Machine>> machines_;
};

}  // namespace cerdr
