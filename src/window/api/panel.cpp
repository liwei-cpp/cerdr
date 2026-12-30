#include "panel.h"

#include <QQmlEngine>

#include "callback.h"
#include "cerdr_api.h"
#include "clipboard_image.h"
#include "common/protocol.h"

// ---- 状态 ----

QVariantMap Panel::status() const {
    return status_ ? *status_ : terminal_ ? terminal_->statusMap() : QVariantMap();
}

void Panel::setStatus(const QVariantMap& s) {
    if (status_ == s) return;
    status_ = s;
    emit statusChanged();
}

// 没有设置过 status 的 mod，用面板中终端的状态
void Panel::followTerminal() {
    CerdrApi* api = status_ ? nullptr : CerdrApi::of(this);
    TerminalInfo* t = api ? api->terminals()->find(input_["term"].toString()) : nullptr;
    if (t == terminal_) return;
    if (terminal_) terminal_->disconnect(this);
    terminal_ = t;
    if (t) connect(t, &TerminalInfo::statusChanged, this, [this] {
        if (!status_) emit statusChanged();
    });
    emit statusChanged();
}

void Panel::componentComplete() {
    QQuickItem::componentComplete();
    connect(this, &Panel::inputChanged, this, &Panel::followTerminal);
    followTerminal();
}

// ---- 命令和文件 ----

void Panel::exec(const QVariantMap& what, const QJSValue& done) {
    QJsonObject p = QJsonObject::fromVariantMap(what);
    CerdrApi* api = CerdrApi::of(this);
    if (!api) return;
    const WorkspaceInfo* w = workspace_ ? workspace_.data() : api->workspaces()->current();
    if (w && !p.contains("cwd")) p["cwd"] = w->folder();
    ask("command.run", p, done);
}

void Panel::readFile(const QString& path, const QJSValue& done) {
    ask("file.read", {{"path", path}}, done);
}

void Panel::writeFile(const QVariantMap& what, const QJSValue& done) {
    ask("file.write", QJsonObject::fromVariantMap(what), done);
}

void Panel::removeFile(const QVariantMap& what, const QJSValue& done) {
    ask("file.remove", QJsonObject::fromVariantMap(what), done);
}

void Panel::ownFolder(const QJSValue& done) {
    CerdrApi* api = CerdrApi::of(this);
    if (!api) return;
    const WorkspaceInfo* w = workspace_ ? workspace_.data() : api->workspaces()->current();
    ask("mod.folder", {{"mod", mod}, {"folder", w ? w->folder() : QString()}}, done);
}

QUrl Panel::fileUrl(const QString& path) const {
    return isLocal() ? QUrl::fromLocalFile(path) : QUrl();
}

bool Panel::isLocal() const {
    const QString machine = workspace_ ? workspace_->machine() : QString();
    return machine.isEmpty() || machine == "local";
}

bool Panel::pasteImage(const QString& folder, const QJSValue& done) {
    if (!clipboardHasImage()) return false;
    const QJsonArray images = clipboardImages();
    qsizetype size = 0;
    bool files = false;
    for (const QJsonValue& image : images) {
        size += image["data"].toString().size();
        files |= image["from"].isString();
    }
    const QString problem = images.isEmpty() ? tr("读不出剪贴板里的图片")
        : size > qsizetype(cerdr::protocol::kMaxMessage) - 65536 ? tr("剪贴板里的图片太大")
        : files && !isLocal() ? tr("现在不能把图片文件粘贴到别的机器上") : QString();
    if (problem.isEmpty()) ask("image.save", {{"folder", folder}, {"images", images}}, done);
    // 与成功时一样，稍后才调用
    else QMetaObject::invokeMethod(this, [this, done, problem] {
        const Watchdog::Turn turn(this);
        giveResult(this, done, {}, problem);
    }, Qt::QueuedConnection);
    return true;
}

void Panel::setWatchedFiles(const QStringList& paths) {
    if (paths == watchedFiles()) return;
    if (!watch_) {
        watch_ = new FileWatch(this);
        connect(watch_, &FileWatch::changed, this, [this](const QString& path) {
            const Watchdog::Turn turn(this);
            emit fileChanged(path);
        });
    }
    watch_->setPaths(paths);
    emit watchedFilesChanged();
}

void Panel::request(const QString& method, QJsonObject p, ServerLink::Callback done) {
    CerdrApi* api = CerdrApi::of(this);
    if (!api) return;
    const WorkspaceInfo* w = workspace_ ? workspace_.data() : api->workspaces()->current();
    if (w && !p.contains("machine")) p["machine"] = w->machine();
    api->link()->request(method, p, std::move(done));
}

void Panel::ask(const QString& method, QJsonObject p, const QJSValue& done) {
    request(method, p, [self = QPointer(this), done](const QJsonObject& ok, const QString& error) {
        // 面板关闭后，回调中用到的内容已经失效
        if (!self) return;
        const Watchdog::Turn turn(self);
        giveResult(self, done, ok, error);
    });
}
