#include "path_kinds.h"

#include <QJsonArray>
#include <utility>

namespace {
constexpr qint64 kFresh = 2000;  // 毫秒。文件随时可能新建或删除
constexpr qsizetype kMany = 5000;
}  // namespace

PathKinds::PathKinds(ServerLink* link, QObject* parent) : QObject(parent), link_(link) {
    clock_.start();
    soon_.setSingleShot(true);
    soon_.setInterval(0);
    connect(&soon_, &QTimer::timeout, this, &PathKinds::ask);
}

PathKinds::Kind PathKinds::of(const QString& machine, const QString& path) {
    const Place place(machine, path);
    const auto it = known_.constFind(place);
    if (it == known_.cend() || clock_.elapsed() - it->at > kFresh) {
        wanted_.insert(place);
        if (!asking_ && !soon_.isActive()) soon_.start();
    }
    return it == known_.cend() ? Unknown : it->kind;
}

void PathKinds::ask() {
    if (asking_ || wanted_.isEmpty()) return;
    const QString machine = wanted_.cbegin()->first;
    QStringList paths;
    for (auto it = wanted_.begin(); it != wanted_.end();) {
        if (it->first != machine) {
            ++it;
            continue;
        }
        paths.append(it->second);
        it = wanted_.erase(it);
    }
    asking_ = true;
    const QJsonObject params{{"machine", machine}, {"paths", QJsonArray::fromStringList(paths)}};
    link_->request("file.kinds", params, [self = QPointer(this), machine, paths](const QJsonObject& ok, const QString&) {
        if (!self) return;
        self->asking_ = false;
        const qint64 now = self->clock_.elapsed();
        if (self->known_.size() > kMany) self->known_.removeIf([now](const auto& i) { return now - i.value().at > kFresh; });
        const QJsonArray kinds = ok["kinds"].toArray();
        bool changed = false;
        for (qsizetype i = 0; i < paths.size(); ++i) {
            const QString kind = kinds[i].toString();
            Known& known = self->known_[{machine, paths[i]}];
            const Kind before = std::exchange(known.kind, kind == "file" ? File : kind == "folder" ? Folder : None);
            known.at = now;
            changed |= before != known.kind;
        }
        if (!self->wanted_.isEmpty()) self->soon_.start();
        if (changed) emit self->changed();
    });
}
