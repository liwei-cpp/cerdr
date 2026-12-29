#include "styles.h"

#include <QJsonArray>
#include <QJsonObject>

#include "callback.h"
#include "cerdr_api.h"

Styles::Styles(CerdrApi* api) : QObject(api), api_(api) {
    connect(api, &CerdrApi::modsChanged, this, &Styles::changed);
}

QVariantList Styles::mods() const { return api_->catalog()->styles(); }
QStringList Styles::unused() const { return api_->catalog()->unusedStyles(); }

void Styles::start(const QStringList& mods, bool fresh, const QJSValue& done) {
    const QString layout = api_->layout()["id"].toString();
    api_->link()->request("style.start", {{"mods", QJsonArray::fromStringList(mods)}, {"fresh", fresh}},
                          [this, mods, layout, done](const QJsonObject& ok, const QString& error) {
        if (error.isEmpty()) {
            PanelInfo* p = idlePanel();
            TerminalInfo* t = p ? terminalOf(p) : nullptr;
            jobs_.prepend({ok["job"].toString(), t ? t->address() : QString(), layout, mods});
            if (t) {
                t->say(ok["message"].toString());
                p->show();
            } else {
                api_->runInTerminal(ok["command"].toString(), ok["cwd"].toString());
            }
        }
        giveResult(this, done, {}, error);
    });
}

TerminalInfo* Styles::terminalOf(const PanelInfo* p) const {
    TerminalInfo* t = api_->terminals()->find(p->input()["term"].toString());
    return t && !t->ended() ? t : nullptr;
}

PanelInfo* Styles::idlePanel() const {
    WorkspaceInfo* w = api_->workspaces()->current();
    if (!w) return nullptr;
    for (QObject* o : w->panels()->items()) {
        auto* p = static_cast<PanelInfo*>(o);
        const TerminalInfo* t = terminalOf(p);
        // 命令由 style.start 决定，窗口重新打开以后也认得。正在工作或者等用户同意时不能替用户输入
        if (t && t->command().startsWith("claude ") && t->command().contains(" .jobs/") &&
            (t->status().state == "idle" || t->status().state == "done"))
            return p;
    }
    return nullptr;
}

PanelInfo* Styles::panelOf(const Job& job) const {
    for (WorkspaceInfo* w : api_->workspaces()->order())
        for (QObject* o : w->panels()->items()) {
            auto* p = static_cast<PanelInfo*>(o);
            const TerminalInfo* t = terminalOf(p);
            if (t && (t->address() == job.term || t->command().contains(job.name))) return p;
        }
    return nullptr;
}

void Styles::generate(const QStringList& mods, const QJSValue& done) { start(mods, true, done); }

void Styles::adjust(const QString& mod, const QJSValue& done) {
    for (const Job& job : jobs_) {
        if (job.layout != api_->layout()["id"] || !job.mods.contains(mod)) continue;
        PanelInfo* p = panelOf(job);
        if (!p) break;  // 更早的对话说的不是现在的样式
        p->show();
        giveResult(this, done, {}, {});
        return;
    }
    start({mod}, false, done);
}

void Styles::reset(const QString& mod, const QJSValue& done) {
    api_->link()->request("style.reset", {{"mod", mod}},
                          [this, done](const QJsonObject& ok, const QString& error) { giveResult(this, done, ok, error); });
}

void Styles::use(const QString& mod, const QString& version, const QJSValue& done) {
    api_->link()->request("style.use", {{"mod", mod}, {"version", version}},
                          [this, done](const QJsonObject& ok, const QString& error) { giveResult(this, done, ok, error); });
}
