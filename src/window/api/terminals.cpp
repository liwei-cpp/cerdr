#include "terminals.h"

#include <QTimer>
#include <QDateTime>
#include <QJsonArray>
#include <QRegularExpression>
#include <cmath>

#include "server_link.h"

TerminalInfo::TerminalInfo(QString address, Terminals* all) : QObject(all), all_(all), address_(std::move(address)) {}

// claude-opus-5-6 → Opus 5.6，有的后面还有日期或者 [1m]。不是这样写的原样显示
static QString modelName(const QString& id) {
    static const QRegularExpression claude("^claude-([a-z]+)-([0-9]+)(?:-([0-9]{1,2}))?(?:-[0-9]{8})?(?:\\[.*\\])?$");
    const auto m = claude.match(id);
    if (!m.hasMatch()) return id;
    const QString family = m.captured(1), minor = m.captured(3);
    return family[0].toUpper() + family.mid(1) + ' ' + m.captured(2) + (minor.isEmpty() ? "" : "." + minor);
}

void TerminalInfo::update(const QJsonObject& i) {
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

    set(program_, i["program"].toString(), &TerminalInfo::programChanged);
    set(running_, i["program"].isString(), &TerminalInfo::runningChanged);
    const QJsonObject agent = i["agent"].toObject();
    model_ = modelName(agent["model"].toString());
    effort_ = agent["effort"].toString();
    contextUsed_ = agent["used"].toInteger(-1);
    exitCode_ = i["exit"].toInt();
    set(ended_, i.contains("exit"), &TerminalInfo::endedChanged);
    updateStatus(i["status"].toObject(), i["notice"].toObject());
}

// 没有报告状态的程序，用它的通知代替
void TerminalInfo::updateStatus(const QJsonObject& status, const QJsonObject& notice) {
    const QJsonObject& from = status.isEmpty() ? notice : status;
    const QString state = status["state"].toString();
    Status next;
    next.state = ended_ ? QStringLiteral("ended") : state.isEmpty() && !notice.isEmpty() ? QStringLiteral("notice") : state;
    next.kind = status["kind"].toString();
    next.text = from[status.isEmpty() ? "text" : "message"].toString();
    next.progress = status["progress"].toInt(-1);
    next.urgency = std::max(Status::urgencyOf(state), notice.isEmpty() ? 0 : Status::urgencyOf("notice"));
    // 时间由经过的毫秒数算出，传输的延迟会带来微小的差别，不算变化
    if (!from.isEmpty()) next.since = double(QDateTime::currentMSecsSinceEpoch()) - from["age"].toDouble();
    if (next.state == status_.state && std::abs(next.since - status_.since) <= 2000) next.since = status_.since;
    const bool agent = !state.isEmpty() && !ended_;
    if (next == status_ && agent == agent_) return;
    status_ = next;
    agent_ = agent;
    emit statusChanged();
}

void TerminalInfo::close() { all_->request("term.close", {{"term", address_}}); }

void TerminalInfo::rename(const QString& name) { all_->request("term.rename", {{"term", address_}, {"name", name}}); }

void TerminalInfo::paste(const QString& text) {
    all_->link_->send({{"t", "term.paste"}, {"term", address_}, {"text", text}});
}

void TerminalInfo::say(const QString& text) {
    paste(text);
    // 连在一起时，agent 会把回车当作粘贴的内容
    QTimer::singleShot(300, this, [this] { all_->link_->send({{"t", "term.text"}, {"term", address_}, {"text", "\r"}}); });
}

// ---- 全部终端 ----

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

bool Terminals::leave(const QString& address) {
    const auto it = viewed_.find(address);
    if (it == viewed_.end() || --*it > 0) return false;
    viewed_.erase(it);
    return true;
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

void Terminals::request(const QString& method, const QJsonObject& params) {
    link_->request(method, params, [this](const QJsonObject&, const QString& error) {
        if (!error.isEmpty()) emit failed(error);
    });
}
