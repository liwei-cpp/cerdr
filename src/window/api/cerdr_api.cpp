#include "cerdr_api.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QQmlEngine>
#include <QRegularExpression>

#include "common/paths.h"
#include "translator.h"

CerdrApi::CerdrApi(QObject* parent)
    : QObject(parent), link_(this), catalog_(&link_, this), terminals_(&link_, this),
      workspaces_(&link_, &terminals_, this), worktrees_(&link_, this), theme_(this), guide_(&link_, this), confirm_(&link_, this),
      watchdog_(this) {
    // 依次请求，工作区的内容到达时，它用到的终端和 mod 都已经就绪。换了语言时后台程序要重新读取 mod，因此先等它
    connect(&link_, &ServerLink::readyChanged, this, [this] {
        if (!link_.ready()) return;
        catalog_.load(safe_, [this] {
            terminals_.load();
            workspaces_.load();
            guide_.load([this] { confirm_.load(); });  // 两件事都要询问时，先问前一件
        });
    });
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &CerdrApi::clipboardChanged);
    connect(&terminals_, &Terminals::failed, this, &CerdrApi::notified);
    connect(&workspaces_, &Workspaces::failed, this, &CerdrApi::notified);
    connect(&catalog_, &Catalog::changed, this, [this] {
        theme_.apply(catalog_.theme());
        emit modsChanged();
        if (settings_ == catalog_.settings()) return;
        settings_ = catalog_.settings();
        emit settingsChanged();
    });
}

QString CerdrApi::shortPath(const QString& path) const {
    const QString home = QDir::homePath();
    return path == home || path.startsWith(home + '/') ? '~' + path.mid(home.size()) : path;
}

QVariant CerdrApi::language(const QString& path) const {
    const QVariantMap found = catalog_.language(path);
    return found.isEmpty() ? QVariant::fromValue(nullptr) : QVariant(found);
}

void CerdrApi::connectServer(bool safe) {
    safe_ = safe;
    if (!safe) theme_.remember(QString::fromStdString(cerdr::stateDir()) + "/window-theme.json");
    link_.open();
}

// ---- 使用功能和 mod ----

void CerdrApi::call(const QString& function, const QVariantMap& input) { start(function, input, {}); }

QStringList CerdrApi::fonts(bool fixedOnly) const {
    QStringList all = QFontDatabase::families();
    all.removeIf([&](const QString& name) { return QFontDatabase::isPrivateFamily(name) || (fixedOnly && !QFontDatabase::isFixedPitch(name)); });
    return all;
}

// mod 为空时由后台选择
void CerdrApi::start(const QString& function, const QVariantMap& input, const QString& mod, PanelInfo* above) {
    const FunctionInfo* f = catalog_.function(function);
    if (f && f->builtin) {
        if (function != "url.open") return emit operationRequested(function, input);
        // 网址可能来自终端里的程序，只允许打开网页
        const QUrl url(input["url"].toString());
        if (url.scheme() == "http" || url.scheme() == "https") QDesktopServices::openUrl(url);
        return;
    }
    if (f && f->providers.isEmpty()) return emit notified(tr("还没有安装能“%1”的 mod，可以在设置中安装").arg(f->title));
    QJsonObject p{{"function", function}, {"input", QJsonObject::fromVariantMap(input)}};
    if (!mod.isEmpty()) p["mod"] = mod;
    openPanel(p, above);
}

void CerdrApi::runInTerminal(const QString& command, const QString& cwd) {
    if (workspaces_.current()) return start("terminal.open", {{"command", command}, {"cwd", cwd}}, {});
    workspaces_.create({{"command", command}, {"folder", cwd}});
}

PanelInfo* CerdrApi::panelFor(const QString& mod) const {
    const ModInfo* info = catalog_.mod(mod);
    WorkspaceInfo* w = workspaces_.current();
    if (!w || !info || info->multiple) return nullptr;
    PanelInfo* other = nullptr;  // 正在做它能做的事
    for (QObject* o : w->panels()->items()) {
        auto* p = static_cast<PanelInfo*>(o);
        if (p->confirms()) continue;  // 不是用户打开的
        if (p->mod() == mod) return p;
        const FunctionInfo* f = p->switchable() ? catalog_.function(p->function()) : nullptr;
        if (f && !other && f->providers.contains(mod)) other = p;
    }
    return other;
}

void CerdrApi::open(const QString& mod) {
    if (PanelInfo* p = panelFor(mod)) {
        p->show();
        if (p->mod() != mod) p->use(mod);
        return;
    }
    link_.request("mod.used", {{"mod", mod}}, nullptr);
    if (!workspaces_.current()) return workspaces_.create({{"mod", mod}, {"folder", startFolder}});
    // 只做一件事，而且这件事有按钮时，与按那个按钮相同，这样同样有标题栏和输入
    const ModInfo* info = catalog_.mod(mod);
    const QStringList does = catalog_.functionsOf(mod);
    if (info && !info->multiple && does.size() == 1 && hasButton(does[0])) return press(does[0], mod);
    openPanel({{"mod", mod}});
}

void CerdrApi::openPanel(QJsonObject p, PanelInfo* above) {
    const QVariantMap size = terminals_.newSize();
    for (auto it = size.begin(); it != size.end(); ++it) p[it.key()] = it->toJsonValue();
    if (WorkspaceInfo* w = workspaces_.current()) {
        p["workspace"] = w->id();
        QJsonObject sizes;  // 后台据此决定左右、上下或标签页
        for (QObject* o : w->panels()->items())
            if (const auto* x = static_cast<PanelInfo*>(o); !x->size.isEmpty())
                sizes[x->id()] = QJsonObject{{"width", x->size.width()}, {"height", x->size.height()}};
        p["sizes"] = sizes;
    }
    link_.request("panel.open", p, [this, above = QPointer(above)](const QJsonObject& ok, const QString& error) {
        if (!error.isEmpty()) return emit notified(error);
        if (ok["scope"] == "window")
            emit windowPanelOpened(ok, above);
        else
            emit panelOpened(ok["panel"].toString());
    });
}

void CerdrApi::toggle(const QString& mod, const QString& function) {
    PanelInfo* p = panelFor(mod);
    if (p && p->mod() == mod && !p->hidden()) return p->close();
    if (p || function.isEmpty()) return open(mod);  // 被挡住时用户是想看它，不是关闭它
    press(function, {});
}

bool CerdrApi::hasButton(const QString& function) const {
    return std::ranges::any_of(catalog_.triggers(), [&](const QJsonObject& t) { return t["on"] == "button" && t["call"] == function; });
}

// 按工具栏上某个功能的按钮。输入写在触发规则里
void CerdrApi::press(const QString& function, const QString& mod) {
    for (const QJsonObject& t : catalog_.triggers())
        if (t["on"] == "button" && t["call"] == function) return run(t, {}, mod);
    start(function, {}, mod);
}

void CerdrApi::pin(const QString& function, const QString& mod) {
    link_.request("function.pin", {{"function", function}, {"mod", mod}}, [this](const QJsonObject&, const QString& error) {
        if (!error.isEmpty()) emit notified(error);
    });
}

QJsonObject CerdrApi::translations() const {
    const Translator* t = Translator::current();
    return t ? t->all() : QJsonObject();
}

void CerdrApi::changeSetting(const QString& name, const QVariant& value) {
    link_.request("settings.set", {{"name", name}, {"value", QJsonValue::fromVariant(value)}}, [this](const QJsonObject&, const QString& error) {
        if (!error.isEmpty()) emit notified(error);
    });
}

// ---- 触发规则 ----

QVariantMap CerdrApi::shortcuts() const {
    QVariantMap found;
    for (const QJsonObject& t : catalog_.triggers()) {
        const QString function = t["call"].toString(), keys = Catalog::keysOf(t).toString(QKeySequence::PortableText).replace("Return", "Enter");
        if (!keys.isEmpty() && !found.contains(function)) found.insert(function, keys);
    }
    return found;
}

std::optional<QJsonObject> CerdrApi::ruleFor(const QString& on, const QVariantMap& values) const {
    const QString target = values[on == "click.url" ? "url" : "path"].toString();
    for (const QJsonObject& t : catalog_.triggers()) {
        if (t["on"] != on) continue;
        const QString match = t["match"].toString();
        if (match.isEmpty()) return t;
        // 按住 Ctrl 时要对屏幕上的每一处判断，因此留着编译好的
        auto pattern = patterns_.find(match);
        if (pattern == patterns_.end()) pattern = patterns_.insert(match, QRegularExpression::fromWildcard(match, Qt::CaseInsensitive));
        // 不含 / 时只比较文件名
        if (pattern->match(match.contains('/') ? target : target.section('/', -1)).hasMatch()) return t;
    }
    return {};
}

void CerdrApi::trigger(const QString& on, const QVariantMap& values) {
    if (const auto rule = ruleFor(on, values)) run(*rule, values);
}

bool CerdrApi::handles(const QString& on, const QVariantMap& values) const {
    const auto rule = ruleFor(on, values);
    const FunctionInfo* f = rule ? catalog_.function((*rule)["call"].toString()) : nullptr;
    return f && (f->builtin || !f->providers.isEmpty());
}

void CerdrApi::run(const QJsonObject& t, const QVariantMap& values, const QString& mod) {
    const QString function = t["call"].toString();
    const QVariantMap written = t["input"].toObject().toVariantMap();
    QVariantMap input;
    for (auto it = written.begin(); it != written.end(); ++it) {
        const QString text = it->toString();
        const QVariant v = text.startsWith('$') ? variable(text.mid(1), values) : *it;
        if (v.isValid()) input.insert(it.key(), v);  // 没有值的可选输入省略
    }
    if (const FunctionInfo* f = catalog_.function(function))
        for (const QString& key : f->required) {
            if (input.contains(key)) continue;
            return emit notified(written[key] == "$pane.repo" ? tr("当前目录不在 git 仓库中")
                                                              : tr("“%1”缺少 %2").arg(f->title, key));
        }
    start(function, input, mod);
}

// 没有值时返回无效的 QVariant
QVariant CerdrApi::variable(const QString& name, const QVariantMap& values) const {
    const WorkspaceInfo* w = workspaces_.current();
    const TerminalInfo* t = activePanel ? terminals_.find(activePanel->input()["term"].toString()) : nullptr;
    QString text;
    if (name == "pane.cwd")
        text = t ? t->cwd() : w ? w->folder() : startFolder;
    else if (name == "pane.repo")
        text = t ? t->repo() : w ? w->repo() : QString();
    else if (name == "line")
        return values["line"].toInt() > 0 ? values["line"] : QVariant();
    else
        text = values[name].toString();
    return text.isEmpty() ? QVariant() : QVariant(text);
}

CerdrApi* CerdrApi::of(QQmlEngine* engine) {
    // 界面中的每个部件都要用，而按名称查找很慢，因此记住
    static QPointer<QQmlEngine> known;
    static QPointer<CerdrApi> api;
    if (engine && (engine != known || !api)) {
        known = engine;
        api = engine->singletonInstance<CerdrApi*>("Cerdr", "Cerdr");
    }
    return engine ? api : nullptr;
}

CerdrApi* CerdrApi::of(const QObject* object) { return of(qmlEngine(object)); }
