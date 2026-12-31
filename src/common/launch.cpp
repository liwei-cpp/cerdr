#include "common/launch.h"

#include <fcntl.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstring>
#include <stdexcept>
#include <thread>

#include "common/paths.h"
#include "common/say.h"

extern char** environ;

namespace cerdr {

int connectServer(const std::string& dir) {
    const std::string path = socketPath(dir);
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (path.size() >= sizeof addr.sun_path) throw std::runtime_error(say("路径过长：{}", path));
    std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    if (::connect(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof addr) == 0) return fd;
    ::close(fd);
    return -1;
}

int connectOrStartServer(const std::string& dir) {
    if (const int fd = connectServer(dir); fd >= 0) return fd;
    const std::string program = siblingProgram("cerdr-server");
    std::string a0 = program, a1 = "--daemon", a2 = "--dir", a3 = dir;
    char* argv[] = {a0.data(), a1.data(), a2.data(), a3.data(), nullptr};
    pid_t pid = -1;
    if (const int e = ::posix_spawnp(&pid, program.c_str(), nullptr, nullptr, argv, environ); e != 0)
        throw std::runtime_error(say("无法启动 {}：{}", program, std::strerror(e)));
    // --daemon 会自行转入后台，前台进程很快结束
    ::waitpid(pid, nullptr, 0);
    using namespace std::chrono_literals;
    for (int i = 0; i < 300; ++i) {
        if (const int fd = connectServer(dir); fd >= 0) return fd;
        std::this_thread::sleep_for(10ms);
    }
    throw std::runtime_error(say("cerdr-server 没有启动，记录见 {}/server.log", dir));
}

}  // namespace cerdr
