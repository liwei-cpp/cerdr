#include "terminals.h"

#include <QDateTime>
#include <QJsonArray>
#include <algorithm>
#include <cmath>

#include "server_link.h"

void TerminalInfo::update(const QJsonObject& i) {
    const QJsonObject status = i["status"].toObject(), notice = i["notice"].toObject();
    const QString state = status["state"].toString();
    set(name_, i["name"].toString(), &TerminalInfo::nameChanged);
    set(command_, i["command"].toString(), &TerminalInfo::commandChanged);
    set(cwd_, i["cwd"].toString(), &TerminalInfo::cwdChanged);
    set(branch_, i["branch"].toString(), &TerminalInfo::branchChanged);
    QString label = tr("终端");
    for (const QString& s : {name_, i["title"].toString(), command_})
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
    set(urgency_,
        state == "blocked" ? 4 : state == "error" ? 3 : state == "done" ? 2 : notified_ ? 1 : 0,
        &TerminalInfo::urgencyChanged);
    exitCode_ = i["exit"].toInt();
    set(ended_, i.contains("exit"), &TerminalInfo::endedChanged);
}

Terminals::Terminals(ServerLink* link, QObject* parent) : QAbstractListModel(parent), link_(link) {
    connect(link, &ServerLink::message, this, &Terminals::received);
    connect(link, &ServerLink::readyChanged, this, [this] {
        if (link_->ready()) return load();
        ready_ = false;
        emit readyChanged();
    });
}

int Terminals::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : count(); }

QVariant Terminals::data(const QModelIndex& index, int role) const {
    if (role != Qt::UserRole || index.row() < 0 || index.row() >= all_.size()) return {};
    return QVariant::fromValue(all_[index.row()]);
}

QHash<int, QByteArray> Terminals::roleNames() const { return {{Qt::UserRole, "terminal"}}; }

// ---- 与 server 保持一致 ----

void Terminals::load() {
    link_->request("term.list", {}, [this](const QJsonObject& ok, const QString& error) {
        if (!error.isEmpty()) return emit failed(error);
        QList<TerminalInfo*> now;
        for (const auto& t : ok["terms"].toArray()) now.append(put(t.toObject()));
        const auto known = all_;
        for (TerminalInfo* t : known)
            if (!now.contains(t)) drop(t);
        if (!current_) {
            TerminalInfo* last = find(ok["current"].toString());
            setCurrent(last ? last : now.isEmpty() ? nullptr : now.last());
        }
        ready_ = true;
        emit readyChanged();
    });
}

void Terminals::received(const QJsonObject& m) {
    const QString type = m["t"].toString();
    if (type == "term.info") {
        put(m);
    } else if (type == "term.exit") {
        if (!m["kept"].toBool()) drop(find(m["term"].toString()));
    } else if (type == "machine.offline") {
        const auto known = all_;
        for (TerminalInfo* t : known)
            if (t->address().startsWith(m["machine"].toString() + '/')) drop(t);
    }
}

TerminalInfo* Terminals::find(const QString& address) const {
    const auto it = std::ranges::find(all_, address, &TerminalInfo::address);
    return it != all_.end() ? *it : nullptr;
}

TerminalInfo* Terminals::put(const QJsonObject& info) {
    const QString address = info["term"].toString();
    TerminalInfo* t = find(address);
    const bool isNew = !t;
    if (isNew) t = new TerminalInfo(address, this);
    t->update(info);
    if (isNew) {
        beginInsertRows({}, count(), count());
        all_.append(t);
        endInsertRows();
    }
    sort();
    return t;
}

void Terminals::drop(TerminalInfo* t) {
    if (!t) return;
    if (t == current_) {
        const qsizetype i = order_.indexOf(t);
        setCurrent(i + 1 < order_.size() ? order_[i + 1] : i > 0 ? order_[i - 1] : nullptr);
    }
    const int row = int(all_.indexOf(t));
    beginRemoveRows({}, row, row);
    all_.removeAt(row);
    endRemoveRows();
    sort();
    t->deleteLater();
}

void Terminals::sort() {
    QList<TerminalInfo*> waiting, rest;
    for (TerminalInfo* t : std::as_const(all_)) (t->urgency() > 0 ? waiting : rest).append(t);
    std::ranges::stable_sort(waiting, [](const TerminalInfo* a, const TerminalInfo* b) {
        return a->urgency() != b->urgency() ? a->urgency() > b->urgency() : a->since() < b->since();
    });
    const QList<TerminalInfo*> order = waiting + rest;
    if (order == order_ && waiting == waiting_) return;
    order_ = order;
    waiting_ = waiting;
    emit orderChanged();
}

// ---- 操作 ----

void Terminals::setCurrent(TerminalInfo* t) {
    if (current_ == t) return;
    current_ = t;
    emit currentChanged();
}

void Terminals::select(TerminalInfo* t) {
    if (t) setCurrent(t);
}

void Terminals::selectNext(int step) {
    const qsizetype n = order_.size();
    if (n > 0) setCurrent(order_[(order_.indexOf(current_) + step + n) % n]);
}

void Terminals::selectWaiting() {
    if (!waiting_.isEmpty()) setCurrent(waiting_[(waiting_.indexOf(current_) + 1) % waiting_.size()]);
}

void Terminals::start(const QVariantMap& what, std::function<void(const QString&)> done) {
    QVariantMap p = newSize_;
    p.insert(what);
    link_->request("term.create", QJsonObject::fromVariantMap(p),
                   [this, done = std::move(done)](const QJsonObject& ok, const QString& error) {
                       if (error.isEmpty()) setCurrent(put(ok));
                       done(error);
                   });
}

void Terminals::create(const QVariantMap& what, const QJSValue& done) {
    start(what, [this, done](const QString& error) {
        if (done.isCallable())
            done.call({error});
        else if (!error.isEmpty())
            emit failed(error);
    });
}

void Terminals::restart(TerminalInfo* t) {
    if (!t) return;
    const QString old = t->address();
    start({{"command", t->command()}, {"cwd", t->cwd()}, {"name", t->name()}}, [this, old](const QString& error) {
        if (!error.isEmpty()) return emit failed(error);
        close(find(old));
    });
}

void Terminals::close(TerminalInfo* t) {
    if (t) request("term.close", {{"term", t->address()}});
}

void Terminals::rename(TerminalInfo* t, const QString& name) {
    if (t) request("term.rename", {{"term", t->address()}, {"name", name}});
}

void Terminals::request(const QString& method, const QJsonObject& params) {
    link_->request(method, params, [this](const QJsonObject&, const QString& error) {
        if (!error.isEmpty()) emit failed(error);
    });
}
