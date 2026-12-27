#include "terminals.h"

#include <QDateTime>
#include <QJsonArray>
#include <cmath>

#include "server_link.h"

void TerminalInfo::update(const QJsonObject& i) {
    const QJsonObject status = i["status"].toObject(), notice = i["notice"].toObject();
    const QString state = status["state"].toString();
    set(name_, i["name"].toString(), &TerminalInfo::nameChanged);
    set(title_, i["title"].toString(), &TerminalInfo::titleChanged);
    set(command_, i["command"].toString(), &TerminalInfo::commandChanged);
    set(cwd_, i["cwd"].toString(), &TerminalInfo::cwdChanged);
    set(branch_, i["branch"].toString(), &TerminalInfo::branchChanged);
    set(repo_, i["repo"].toString(), &TerminalInfo::repoChanged);
    const QString project = i["project"].toString();
    set(project_, project.isEmpty() ? cwd_ : project, &TerminalInfo::projectChanged);
    QString label = tr("终端");
    for (const QString& s : {name_, title_, command_})
        if (!s.isEmpty()) {
            label = s.size() > 60 ? s.left(60) + QStringLiteral("…") : s;
            break;
        }
    set(label_, label, &TerminalInfo::labelChanged);

    bool entered = set(state_, state, &TerminalInfo::stateChanged);
    entered |= set(notified_, !notice.isEmpty(), &TerminalInfo::notifiedChanged);
    set(waitingFor_, status["kind"].toString(), &TerminalInfo::waitingForChanged);
    set(message_, (status.isEmpty() ? notice["text"] : status["message"]).toString(),
        &TerminalInfo::messageChanged);
    set(progress_, status["progress"].toInt(-1), &TerminalInfo::progressChanged);
    // 时间由经过的毫秒数算出，传输的延迟会带来微小的差别，不算变化
    const double age = (status.isEmpty() ? notice["age"] : status["age"]).toDouble();
    const double since = double(QDateTime::currentMSecsSinceEpoch()) - age;
    if (entered || std::abs(since - since_) > 2000) set(since_, since, &TerminalInfo::sinceChanged);
    set(urgency_, std::max(Status::urgencyOf(state), notified_ ? 1 : 0), &TerminalInfo::urgencyChanged);
    set(program_, i["program"].toString(), &TerminalInfo::programChanged);
    set(running_, i["program"].isString(), &TerminalInfo::runningChanged);
    exitCode_ = i["exit"].toInt();
    set(ended_, i.contains("exit"), &TerminalInfo::endedChanged);
}

Status TerminalInfo::status() const {
    return {ended_ ? QStringLiteral("ended") : state_.isEmpty() && notified_ ? QStringLiteral("notice") : state_,
            waitingFor_, message_, progress_, since_, urgency_};
}

Terminals::Terminals(ServerLink* link, QObject* parent) : ObjectList("terminal", parent), link_(link) {
    connect(link, &ServerLink::message, this, &Terminals::received);
}

void Terminals::load() {
    link_->request("term.list", {}, [this](const QJsonObject& ok, const QString& error) {
        if (!error.isEmpty()) return emit failed(error);
        QList<QObject*> gone = items();
        for (const auto& t : ok["terms"].toArray()) gone.removeOne(put(t.toObject()));
        for (QObject* t : gone) drop(static_cast<TerminalInfo*>(t));
    });
}

void Terminals::received(const QJsonObject& m) {
    const QString type = m["t"].toString();
    if (type == "term.info") {
        put(m);
    } else if (type == "term.exit") {
        if (!m["kept"].toBool()) drop(find(m["term"].toString()));
    } else if (type == "machine.offline") {
        const auto known = items();
        for (QObject* o : known)
            if (auto* t = static_cast<TerminalInfo*>(o); t->address().startsWith(m["machine"].toString() + '/')) drop(t);
    }
}

TerminalInfo* Terminals::find(const QString& address) const {
    for (QObject* o : items())
        if (auto* t = static_cast<TerminalInfo*>(o); t->address() == address) return t;
    return nullptr;
}

TerminalInfo* Terminals::put(const QJsonObject& info) {
    const QString address = info["term"].toString();
    TerminalInfo* t = find(address);
    const bool isNew = !t;
    if (isNew) t = new TerminalInfo(address, this);
    t->update(info);
    if (isNew) append(t);
    emit changed();
    return t;
}

void Terminals::drop(TerminalInfo* t) {
    if (!t) return;
    take(t);
    emit changed();
    t->deleteLater();
}

void Terminals::close(TerminalInfo* t) {
    if (t) request("term.close", {{"term", t->address()}});
}

void Terminals::paste(TerminalInfo* t, const QString& text) {
    if (t) link_->send({{"t", "term.paste"}, {"term", t->address()}, {"text", text}});
}

void Terminals::rename(TerminalInfo* t, const QString& name) {
    if (t) request("term.rename", {{"term", t->address()}, {"name", name}});
}

void Terminals::request(const QString& method, const QJsonObject& params) {
    link_->request(method, params, [this](const QJsonObject&, const QString& error) {
        if (!error.isEmpty()) emit failed(error);
    });
}
