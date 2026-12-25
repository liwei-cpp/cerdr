#include "server/hub.h"

#include "common/address.h"

namespace cerdr {

Connection* Request::client() const { return hub_->client(client_); }

void Request::ok(Json result) const {
    if (Connection* c = client()) c->send({{"t", "res"}, {"id", id_}, {"ok", std::move(result)}});
}

void Request::fail(const std::string& code, const std::string& message) const {
    if (Connection* c = client())
        c->send({{"t", "res"}, {"id", id_}, {"err", {{"code", code}, {"message", message}}}});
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

void Hub::broadcast(const Json& event) {
    for (const auto& [serial, c] : clients_)
        if (c->greeted) c->send(event);
}

void Hub::received(Connection& c, Json m) {
    const std::string type = text(m, "t");
    if (!c.greeted) {
        if (type != "hello") return c.close();
        c.greeted = true;
        c.role = text(m, "role");
        return c.send(helloMessage());
    }
    if (type == "req") return dispatch(c, std::move(m));
    const auto a = TermAddr::parse(text(m, "term"));
    if (!a) return;
    if (!a->isLocal()) return remote_->forwardInput(c, a->machine(), std::move(m));
    // 没有登记的类型来自更新的版本，忽略
    if (const auto h = inputs_.find(type); h != inputs_.end()) h->second(c, m);
}

void Hub::dispatch(Connection& c, Json m) {
    const Request r(*this, c.serial, m.contains("id") ? m["id"] : Json(),
                    m.contains("p") && m["p"].is_object() ? m["p"] : Json::object());
    try {
        std::string machine = text(r.params, "machine", std::string(kLocalMachine));
        if (r.params.contains("term")) {
            const auto a = TermAddr::parse(text(r.params, "term"));
            if (!a) throw RequestError("bad_address", "终端地址应写作 机器/编号");
            machine = a->machine();
        }
        if (machine != kLocalMachine) return remote_->forwardRequest(c, machine, std::move(m));
        const std::string method = text(m, "m");
        const auto h = requests_.find(method);
        if (h == requests_.end()) throw RequestError("unknown_method", "不支持 " + method);
        h->second(r);
    } catch (const RequestError& e) {
        r.fail(e.code, e.what());
    } catch (const std::exception& e) {
        r.fail("failed", e.what());
    }
}

}  // namespace cerdr
