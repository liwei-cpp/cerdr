#include "server/machines.h"

#include <signal.h>

#include "common/address.h"
#include "common/say.h"

namespace cerdr {
namespace {

// 把消息中的地址改为指定机器。每个 server 都把自己叫作 local，名字由连接方决定
void renameMachine(Json& m, const std::string& machine) {
    const auto rename = [&](Json& holder, const char* key, bool onlyLocal = false) {
        const auto a = TermAddr::parse(text(holder, key));
        if (a && (a->isLocal() || !onlyLocal)) holder[key] = a->on(machine).str();
    };
    if (!m.is_object()) return;
    rename(m, "term");
    rename(m, "current", true);
    if (const auto it = m.find("terms"); it != m.end() && it->is_array())
        for (Json& t : *it)
            if (t.is_object()) rename(t, "term");
    // 正在使用 worktree 的程序各在哪个终端里
    if (const auto it = m.find("worktrees"); it != m.end() && it->is_array())
        for (Json& t : *it)
            if (const auto users = t.find("users"); users != t.end() && users->is_array())
                for (Json& u : *users)
                    if (u.is_object()) rename(u, "term");
}

// 不需要应答的请求
Json notice(const std::string& method, const Json& params) { return {{"t", "req"}, {"id", 0}, {"m", method}, {"p", params}}; }

std::string localAddress(const std::string& term) {
    return TermAddr::parse(term)->on(kLocalMachine).str();
}

}  // namespace

struct Machines::Machine {
    MachineSpec spec;
    Machines* owner = nullptr;
    Connection* link = nullptr;
    uv_process_t* process = nullptr;
    std::uint64_t nextId = 1;
    struct Pending {
        Request request;
        bool attach;  // 新建并接上：应答时才知道地址
    };
    std::map<std::uint64_t, Pending> pending;
    std::map<std::string, std::set<std::uint64_t>> viewers;  // 地址 → 正在显示它的窗口
};

Machines::Machines(uv_loop_t* loop, Hub& hub, std::vector<MachineSpec> specs) : loop_(loop), hub_(hub) {
    for (auto& spec : specs) {
        auto m = std::make_unique<Machine>();
        m->spec = std::move(spec);
        m->owner = this;
        const std::string name = m->spec.name;
        machines_.emplace(name, std::move(m));
    }
    hub.setRemote(*this);
    hub.onClosed([this](Connection& c) { clientClosed(c); });
}

Machines::~Machines() = default;

void Machines::stop() {
    for (auto& [name, m] : machines_)
        if (m->process) uv_process_kill(m->process, SIGTERM);
}

void Machines::connect(Machine& m) {
    auto* link = new Connection(
        loop_, true,
        {[this, &m](Connection&, Json msg) { received(m, std::move(msg)); },
         [this, &m](Connection& c) { if (m.link == &c) lost(m); }, nullptr});
    auto* process = new uv_process_t;
    process->data = &m;
    std::vector<char*> argv;
    for (auto& a : m.spec.argv) argv.push_back(a.data());
    argv.push_back(nullptr);
    uv_stdio_container_t io[3];
    io[0].flags = static_cast<uv_stdio_flags>(UV_CREATE_PIPE | UV_READABLE_PIPE);
    io[0].data.stream = reinterpret_cast<uv_stream_t*>(link->output());
    io[1].flags = static_cast<uv_stdio_flags>(UV_CREATE_PIPE | UV_WRITABLE_PIPE);
    io[1].data.stream = reinterpret_cast<uv_stream_t*>(link->input());
    io[2].flags = UV_INHERIT_FD;
    io[2].data.fd = 2;
    uv_process_options_t o{};
    o.file = argv[0];
    o.args = argv.data();
    o.stdio = io;
    o.stdio_count = 3;
    o.exit_cb = [](uv_process_t* p, int64_t, int) {
        auto* m = static_cast<Machine*>(p->data);
        if (m->process == p) m->process = nullptr;
        uv_close(reinterpret_cast<uv_handle_t*>(p),
                 [](uv_handle_t* h) { delete reinterpret_cast<uv_process_t*>(h); });
    };
    if (const int r = uv_spawn(loop_, process, &o); r != 0) {
        uv_close(reinterpret_cast<uv_handle_t*>(process),
                 [](uv_handle_t* h) { delete reinterpret_cast<uv_process_t*>(h); });
        link->close();
        throw RequestError("machine_offline", say("无法连接 {}：{}", m.spec.name, uv_strerror(r)));
    }
    m.process = process;
    m.link = link;
    link->start();
    link->send(helloMessage());
    for (const auto& [method, params] : told_) link->send(notice(method, params));
}

void Machines::tell(const std::string& method, Json params) {
    const Json message = notice(method, params);
    told_[method] = std::move(params);
    for (auto& [name, m] : machines_)
        if (m->link) m->link->send(message);
}

void Machines::forwardRequest(const Request& r, const std::string& machine, const std::string& method) {
    const auto found = machines_.find(machine);
    if (found == machines_.end())
        throw RequestError("unknown_machine", say("没有名为 {} 的机器", machine));
    Machine& m = *found->second;
    if (!m.link) connect(m);

    Json p = r.params;
    const std::string term = text(p, "term");
    p.erase("machine");
    renameMachine(p, std::string(kLocalMachine));
    if (method == "term.attach" && r.client()) {
        m.viewers[term].insert(r.clientSerial());
        if (flag(p, "focused") && focused) focused(term);
    }
    if (method == "term.detach") {
        auto& viewers = m.viewers[term];
        viewers.erase(r.clientSerial());
        if (!viewers.empty()) return r.ok();  // 还有其它窗口在显示它
        m.viewers.erase(term);
    }
    const std::uint64_t id = m.nextId++;
    m.pending.emplace(id, Machine::Pending{r, method == "term.create" && flag(p, "attach")});
    m.link->send({{"t", "req"}, {"id", id}, {"m", method}, {"p", std::move(p)}});
}

void Machines::forwardInput(Connection&, const std::string& machine, Json msg) {
    const auto found = machines_.find(machine);
    if (found == machines_.end()) return;
    if (text(msg, "t") == "term.focus" && flag(msg, "focused") && focused) focused(text(msg, "term"));
    // 断线期间的输入直接丢弃，不能在重新连接后突然生效
    if (!found->second->link) return;
    renameMachine(msg, std::string(kLocalMachine));
    found->second->link->send(msg);
}

// 其它机器只能发来应答和登记过的事件，不能要求本机做任何事（docs/architecture.md 第 8 节）
void Machines::received(Machine& m, Json msg) {
    const std::string type = text(msg, "t");
    if (type == "res") {
        if (!msg.contains("id") || !msg["id"].is_number_unsigned()) return;
        const auto it = m.pending.find(msg["id"].get<std::uint64_t>());
        if (it == m.pending.end()) return;
        const Machine::Pending p = std::move(it->second);
        m.pending.erase(it);
        if (!msg.contains("ok")) {
            const Json err = msg.contains("err") && msg["err"].is_object() ? msg["err"] : Json::object();
            return p.request.fail(text(err, "code", "failed"), text(err, "message"));
        }
        renameMachine(msg["ok"], m.spec.name);
        if (const Connection* c = p.request.client(); c && p.attach)
            m.viewers[text(msg["ok"], "term")].insert(c->serial);
        return p.request.ok(std::move(msg["ok"]));
    }
    const auto audience = hub_.remoteEvent(type);
    if (!audience) return;
    renameMachine(msg, m.spec.name);
    const std::string term = text(msg, "term");
    if (audience == Hub::Audience::Everyone) {
        if (type == "term.exit" && !flag(msg, "kept")) m.viewers.erase(term);
        return hub_.broadcast(msg);
    }
    if (const auto it = m.viewers.find(term); it != m.viewers.end())
        for (const std::uint64_t serial : it->second)
            if (Connection* c = hub_.client(serial)) c->send(msg);
}

void Machines::clientClosed(Connection& c) {
    for (auto& [name, m] : machines_) {
        for (auto it = m->viewers.begin(); it != m->viewers.end();) {
            it->second.erase(c.serial);
            if (!it->second.empty()) {
                ++it;
                continue;
            }
            if (m->link)
                m->link->send(notice("term.detach", {{"term", localAddress(it->first)}}));
            it = m->viewers.erase(it);
        }
    }
}

void Machines::lost(Machine& m) {
    m.link = nullptr;
    const auto pending = std::exchange(m.pending, {});
    for (const auto& [id, p] : pending)
        p.request.fail("machine_offline", say("与 {} 的连接已断开", m.spec.name));
    m.viewers.clear();
    hub_.broadcast({{"t", "machine.offline"}, {"machine", m.spec.name}});
}

}  // namespace cerdr
