#include "file_watch.h"

#include <QJsonArray>
#include <QPointer>

#include "panel.h"

namespace {
constexpr int kEvery = 1000;  // 毫秒
}

FileWatch::FileWatch(Panel* panel) : QObject(panel), panel_(panel) {
    timer_.setInterval(kEvery);
    connect(&timer_, &QTimer::timeout, this, &FileWatch::check);
    connect(panel, &QQuickItem::visibleChanged, this, &FileWatch::update);
}

void FileWatch::setPaths(const QStringList& paths) {
    paths_ = paths;
    stamps_.removeIf([&](const auto& i) { return !paths_.contains(i.key()); });
    update();
}

void FileWatch::update() {
    if (paths_.isEmpty() || !panel_->isVisible()) return timer_.stop();
    timer_.start();
    check();
}

void FileWatch::check() {
    if (asking_) return;
    asking_ = true;
    panel_->request("file.stamps", {{"paths", QJsonArray::fromStringList(paths_)}},
                    [self = QPointer(this), asked = paths_](const QJsonObject& ok, const QString& error) {
        if (!self) return;
        self->asking_ = false;
        const QJsonArray stamps = ok["stamps"].toArray();
        if (!error.isEmpty() || stamps.size() != asked.size()) return;
        QStringList changed;
        for (qsizetype i = 0; i < asked.size(); ++i) {
            const QString stamp = stamps[i].toString();
            if (!self->paths_.contains(asked[i])) continue;
            const auto it = self->stamps_.constFind(asked[i]);
            if (it != self->stamps_.cend() && *it == stamp) continue;
            self->stamps_[asked[i]] = stamp;
            changed.append(asked[i]);
        }
        const bool more = self->paths_ != asked;  // 等待期间又打开了别的
        // mod 可能在回应时关闭面板
        for (const QString& path : changed)
            if (self) emit self->changed(path);
        if (self && more) self->update();
    });
}
