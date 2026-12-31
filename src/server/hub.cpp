#include "server/hub.h"

#include <algorithm>

#include "common/address.h"
#include "common/say.h"

namespace cerdr {

Connection* Request::client() const { return hub_->client(client_); }

void Request::ok(Json result) const { reply_(result, nullptr); }

void Request::fail(const std::string& code, const std::string& message) const {
    const RequestError e(code, message);
    reply_({}, &e);
}

std::optional<Hub::Audience> Hub::remoteEvent(const std::string& type) const {
    const auto it = remoteEvents_.find(type);
    return it != remoteEvents_.end() ? std::optional(it->second) : std::nullopt;
}

void Hub::accept(uv_stream_t* listener) {
    auto* c = new Connection(listener->loop, false,
                             {[this](Connection& c, Json m) { received(c, std::move(m)); },
                              [this](Connection& c) {
                                  clients_.erase(c.serial);
                                  for (const auto& h : closed_) h(c);
                              },
                              [this](Connection& c) {
                                  for (const auto& h : drained_) h(c);
                              }});
    c->serial = nextSerial_++;
    clients_[c->serial] = c;
    if (uv_accept(listener, reinterpret_cast<uv_stream_t*>(c->input())) != 0) return c->close();
    c->start();
}

Connection* Hub::client(std::uint64_t serial) const {
    const auto it = clients_.find(serial);
    return it != clients_.end() ? it->second : nullptr;
}

bool Hub::connected(const std::string& role) const {
    return std::ranges::any_of(clients_, [&](const auto& c) { return c.second->greeted && c.second->role == role; });
}

void Hub::broadcast(const Json& event) {
    for (const auto& [serial, c] : clients_)
        if (c->greeted) c->send(event);
    for (const auto& h : listeners_) h(event);
}

void Hub::call(std::uint64_t client, const std::string& method, Json params, Request::Reply done) {
    dispatch(Request(*this, client, std::move(params), std::move(done)), method);
}

void Hub::received(Connection& c, Json m) {
    const std::string type = text(m, "t");
    if (!c.greeted) {
        if (type != "hello") return c.close();
        c.greeted = true;
        c.role = text(m, "role");
        return c.send(helloMessage());
    }
    if (type == "req") {
        const Request r(*this, c.serial, m.contains("p") && m["p"].is_object() ? m["p"] : Json::object(),
                        [this, serial = c.serial, id = m.contains("id") ? m["id"] : Json()](
                            const Json& ok, const RequestError* e) {
                            Connection* c = client(serial);
                            if (!c) return;
                            if (e)
                                c->send({{"t", "res"}, {"id", id}, {"err", {{"code", e->code}, {"message", e->what()}}}});
                            else
                                c->send({{"t", "res"}, {"id", id}, {"ok", ok}});
                        });
        return dispatch(r, text(m, "m"));
    }
    const auto a = TermAddr::parse(text(m, "term"));
    if (!a) return;
    if (!a->isLocal()) return remote_->forwardInput(c, a->machine(), std::move(m));
    // 没有登记的类型来自更新的版本，忽略
    if (const auto h = inputs_.find(type); h != inputs_.end()) h->second(c, m);
}

void Hub::dispatch(const Request& r, const std::string& method) {
    try {
        const auto it = requests_.find(method);
        if (it != requests_.end() && it->second.local) return it->second.handler(r);
        std::string machine = text(r.params, "machine", std::string(kLocalMachine));
        if (r.params.contains("term")) {
            const auto a = TermAddr::parse(text(r.params, "term"));
            if (!a) throw RequestError("bad_address", say("终端地址应写作 机器/编号"));
            machine = a->machine();
        }
        if (machine != kLocalMachine) return remote_->forwardRequest(r, machine, method);
        if (it == requests_.end()) throw RequestError("unknown_method", say("不支持 {}", method));
        it->second.handler(r);
    } catch (const RequestError& e) {
        r.fail(e.code, e.what());
    } catch (const std::exception& e) {
        r.fail("failed", e.what());
    }
}

}  // namespace cerdr
