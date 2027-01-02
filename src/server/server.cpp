#include "server/server.h"

#include <fcntl.h>
#include <signal.h>
#include <sys/file.h>
#include <unistd.h>

#include <cstdlib>
#include <optional>
#include <stdexcept>
#include <string>

#include "common/language.h"
#include "common/paths.h"
#include "common/say.h"
#include "server/themes.h"

namespace cerdr {
namespace {

// libuv 1.49 以前用 io_uring 时，文件关闭以后才取消监视。正在启动的另一个终端还短暂地留着这个文件，
// 就取消不掉，它的“已挂断”会算到后来用同一个编号的连接上，把那个连接关掉。Ubuntu 24.04 中是 1.48。
// 它只在建立第一个循环时读取这个变量，之后恢复原样，不传给终端里的程序
uv_loop_t* initLoop(uv_loop_t* loop) {
    constexpr const char* kName = "UV_USE_IO_URING";
    const bool delays = uv_version() < (1 << 16 | 49 << 8);
    const char* const set = std::getenv(kName);
    const std::optional<std::string> before = set ? std::optional<std::string>(set) : std::nullopt;
    if (delays) ::setenv(kName, "0", 1);
    uv_loop_init(loop);
    if (delays && before) ::setenv(kName, before->c_str(), 1);
    else if (delays) ::unsetenv(kName);
    return loop;
}

}  // namespace

Server::Server(std::string dir, std::vector<MachineSpec> machines)
    : dir_(std::move(dir)), files_(initLoop(&loop_)), machines_(&loop_, hub_, std::move(machines)),
      terminals_(&loop_, hub_, files_, dir_),
      catalog_(&loop_, hub_, {bundledDir(), configDir(), interfaceLanguage()}, stateDir() + "/state.json"),
      workspaces_(hub_, catalog_, files_), calls_(&loop_, hub_, catalog_, workspaces_, dir_), commands_(&loop_, hub_), languages_(&loop_, hub_), documents_(&loop_, hub_),
      worktrees_(&loop_, hub_, catalog_, dir_), installs_(hub_, catalog_, stateDir() + "/packages"), styles_(&loop_, hub_, catalog_),
      guide_(&loop_, hub_, catalog_, claudeDir(), stateDir() + "/agent-guide.json"),
      hook_(&loop_, hub_, catalog_, claudeDir(), stateDir() + "/claude-hook.json"),
      crashes_(&loop_, hub_, catalog_, stateDir() + "/mod-crashes.json"), sounds_(&loop_, hub_, catalog_, terminals_),
      restore_(&loop_, workspaces_, stateDir() + "/workspaces.json") {
    machines_.focused = [this](const std::string& term) { terminals_.setCurrent(term); };
    calls_.answered = [this](const std::string& workspace) { sounds_.answered(workspace); };
    // 终端按本机的主题上色，在哪台机器上都一样
    auto recolor = [this, used = Json()]() mutable {
        const Json& theme = catalog_.data().theme;
        Json colors = Json::object();
        for (const char* name : {"terminalText", "terminalBackground", "terminalCursor", "terminalColors"})
            if (const auto it = theme.find(name); it != theme.end()) colors[name] = *it;
        if (colors == used) return;  // 改了别的设置。这时也不能盖掉连接过来的机器指定的颜色
        used = colors;
        terminals_.setColors(terminalColorsOf(colors));
        machines_.tell("term.colors", std::move(colors));
    };
    recolor();
    catalog_.onChanged(recolor);
    auto translate = [this, used = std::string()]() mutable {
        if (const std::string& now = catalog_.dirs().language; now != used) machines_.tell("interface.language", {{"language", used = now}});
    };
    translate();
    catalog_.onChanged(translate);
    terminals_.environment = [this] { return hook_.environment(); };
    hub_.onRequest("server.stop", [this](const Request& r) {
        restore_.stopping();
        r.ok();
        // 稍等片刻，让应答先发送出去
        auto* t = new uv_timer_t;
        uv_timer_init(&loop_, t);
        uv_timer_start(t, [](uv_timer_t* t) { uv_stop(t->loop); }, 50, 0);
    });
}

Server::~Server() {
    if (lockFd_ >= 0) ::close(lockFd_);
}

bool Server::run() {
    ensurePrivateDir(dir_);
    // 锁随进程结束自动释放，因此留下的旧套接字可以放心删除
    lockFd_ = ::open((dir_ + "/server.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lockFd_ < 0) throw std::runtime_error(say("无法创建 {}/server.lock", dir_));
    if (::flock(lockFd_, LOCK_EX | LOCK_NB) != 0) return false;

    const std::string path = socketPath(dir_);
    ::unlink(path.c_str());
    uv_pipe_init(&loop_, &listener_, 0);
    listener_.data = this;
    if (const int r = uv_pipe_bind(&listener_, path.c_str()); r != 0)
        throw std::runtime_error(say("无法监听 {}：{}", path, uv_strerror(r)));
    uv_signal_init(&loop_, &childSignal_);
    childSignal_.data = this;
    uv_signal_start(
        &childSignal_,
        [](uv_signal_t* s, int) { static_cast<Server*>(s->data)->terminals_.processesExited(); }, SIGCHLD);
    for (auto [handle, sig] : {std::pair{&termSignal_, SIGTERM}, std::pair{&intSignal_, SIGINT}}) {
        uv_signal_init(&loop_, handle);
        uv_signal_start(handle, [](uv_signal_t* s, int) { uv_stop(s->loop); }, sig);
    }
    // 恢复以后才接受连接，窗口看到的就是完整的工作区
    restore_.start([this] {
        uv_listen(reinterpret_cast<uv_stream_t*>(&listener_), 64, [](uv_stream_t* s, int status) {
            if (status == 0) static_cast<Server*>(s->data)->hub_.accept(s);
        });
    });
    uv_run(&loop_, UV_RUN_DEFAULT);

    restore_.interrupted();
    terminals_.stop();
    commands_.stop();
    languages_.stop();
    machines_.stop();
    ::unlink(path.c_str());
    return true;
}

}  // namespace cerdr
