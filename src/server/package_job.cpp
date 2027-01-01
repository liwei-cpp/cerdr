#include "server/package_job.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <regex>

#include "common/paths.h"
#include "common/say.h"
#include "server/git_run.h"
#include "server/interface_version.h"
#include "server/text_file.h"

namespace fs = std::filesystem;

namespace cerdr {
namespace {

constexpr int kDeepest = 3;                     // 在仓库中往下找几层
constexpr const char* kSource = ".source.json";  // 从哪里取得，写在它自己的目录里

// 仓库的地址，和它在其中的目录（写作 #目录，在根上时为空）
struct From {
    std::string url, folder;
    explicit From(const std::string& given) {
        const auto hash = given.find('#');
        url = given.substr(0, hash);
        if (hash != std::string::npos) folder = given.substr(hash + 1);
        while (!url.empty() && url.back() == ' ') url.pop_back();
        while (!url.empty() && url.front() == ' ') url.erase(0, 1);
        while (url.size() > 1 && url.back() == '/') url.pop_back();
        if (url.empty()) throw Failure("failed", say("没有写仓库的地址"));
    }
    std::string whole() const { return folder.empty() ? url : url + '#' + folder; }
};

// 一个 mod 或 layout 放在哪里
struct Place {
    std::string kind, id;
    fs::path folder;
    Place(const Json& p, std::string kind_, std::string id_) : kind(std::move(kind_)), id(std::move(id_)) {
        if (kind != "mod" && kind != "layout") throw Failure("bad_request", say("只能安装 mod 和 layout"));
        if (id.empty() || id.starts_with('.') || id.contains('/')) throw Failure("failed", say("“{}”不能用作名称", id));
        folder = fs::path(text(p, "config")) / (kind == "mod" ? "mods" : "layouts");
    }
    fs::path now() const { return folder / id; }
    // 以点开头的不会当成 mod 或 layout
    fs::path fresh() const { return folder / (".new-" + id); }
    fs::path old() const { return folder / (".old-" + id); }
};

bool there(const fs::path& p) {
    std::error_code ec;
    return fs::exists(fs::symlink_status(p, ec));
}

std::string fileOf(const std::string& kind) { return kind + ".json"; }

// 读取 mod.json 或 layout.json。不能使用时在 problem 中说明
Json described(const fs::path& folder, const fs::path& file, const std::string& kind, const std::string& id) {
    Json out{{"kind", kind}, {"id", id}, {"title", id}};
    const auto content = readText(file.string());
    const Json j = content ? Json::parse(*content, nullptr, false, true) : Json();
    if (!j.is_object()) {
        out["problem"] = say("{} 写错了，不能读取", file.filename().string());
        return out;
    }
    if (kind == "mod") out["id"] = text(j, "id");
    const auto texts = readText((folder / "i18n" / (currentLanguage() + ".json")).string());
    const Json translated = texts ? Json::parse(*texts, nullptr, false, true) : Json();
    for (const char* k : {"title", "description"})
        if (const std::string given = text(j, k); !given.empty()) {
            const std::string other = translated.is_object() ? text(translated, given.c_str()) : "";
            out[k] = other.empty() ? given : other;
        }
    if (const std::string wrong = interfaceProblem(j); !wrong.empty()) out["problem"] = wrong;
    return out;
}

Json sourceOf(const fs::path& folder) {
    const auto content = readText((folder / kSource).string());
    Json j = content ? Json::parse(*content, nullptr, false) : Json();
    return j.is_object() && !text(j, "from").empty() ? j : Json();
}

// ---- 仓库 ----

struct Repository {
    fs::path root;
    std::string commit, date;
    std::string version;  // 它的版本标签。跟着分支时为空
};

// 远程现在是什么情况
struct Remote {
    std::string branch, head;       // 默认的分支，和它最新的提交
    std::string version, released;  // 最新的版本标签，和它的提交。没有时为空
};

// v1.2.3 或者 v1.2，v 可以不写。带后缀的是作者在试发布，不算
std::optional<std::array<int, 3>> numbersOf(const std::string& tag) {
    static const std::regex form("v?([0-9]{1,9})\\.([0-9]{1,9})(?:\\.([0-9]{1,9}))?");
    std::smatch m;
    if (!std::regex_match(tag, m, form)) return {};
    return std::array{std::stoi(m[1]), std::stoi(m[2]), m[3].matched ? std::stoi(m[3]) : 0};
}

// git ls-remote --symref 的输出
Remote readRemote(const std::string& listed) {
    Remote out;
    std::map<std::string, std::string> tags;
    for (const std::string& line : split(listed, '\n')) {
        const auto tab = line.find('\t');
        if (tab == std::string::npos) continue;
        const std::string value = line.substr(0, tab);
        std::string name = line.substr(tab + 1);
        if (name == "HEAD" && value.starts_with("ref: refs/heads/")) out.branch = value.substr(16);
        else if (name == "HEAD") out.head = value;
        else if (name.starts_with("refs/tags/")) {
            name.erase(0, 10);
            if (name.ends_with("^{}")) name.resize(name.size() - 3);  // 带说明的标签，这一行才是它的提交，在后面
            tags[name] = value;
        }
    }
    std::optional<std::array<int, 3>> best;
    for (const auto& [name, commit] : tags)
        if (const auto n = numbersOf(name); n && (!best || *n > *best)) {
            best = n;
            out.version = name;
            out.released = commit;
        }
    return out;
}

// 下载过的仓库。同一个仓库的版本标签和分支各放一份
class Repositories {
public:
    explicit Repositories(const Json& p) : cache_(text(p, "cache")), cached_(flag(p, "cached")) {}

    // 稳定版：最新的版本标签，没有时是分支上最新的。latest 为真时总是后者。同一个仓库只取一次
    const Repository& get(const std::string& url, bool latest) {
        const auto key = std::pair(url, latest);
        if (const auto it = seen_.find(key); it != seen_.end()) return it->second;
        if (cached_)
            for (const bool released : {true, false})
                if (const auto r = released && latest ? std::nullopt : had(place(url, released))) return seen_[key] = *r;
        const Remote& now = ask(url);
        const bool released = !latest && !now.version.empty();
        const fs::path to = place(url, released);
        std::error_code ec;
        if (!latest && !released) fs::remove_all(place(url, true), ec);  // 版本标签都去掉了
        const auto before = had(to);
        if (!before || before->commit != (released ? now.released : now.head)) fetch(url, released ? "refs/tags/" + now.version : "HEAD", now.head, to);
        safely(to, {"clean", "-ffdxq"});
        if (released) writeText((to / kVersion).string(), now.version);
        const auto after = had(to);
        if (!after) throw Failure("failed", say("仓库里还没有提交"));
        return seen_[key] = *after;
    }

    // 远程现在是什么情况。同一个仓库只问一次
    const Remote& ask(const std::string& url) {
        if (const auto it = remotes_.find(url); it != remotes_.end()) return it->second;
        std::error_code ec;
        if ((url.starts_with('/') || url.starts_with('~')) && !fs::is_directory(expandHome(url), ec))
            throw Failure("failed", say("不能取得 {}：没有这个目录", url));
        fs::create_directories(cache_);
        const Result r = safely(cache_, {"ls-remote", "--symref", "--", expandHome(url), "HEAD", "refs/tags/*"});
        if (r.code != 0) throw failed(url, r);
        const Remote now = readRemote(r.out);
        if (now.head.empty()) throw Failure("failed", say("仓库里还没有提交"));
        return remotes_[url] = now;
    }

    // 用户已经看过的那一次提交。仓库又变了，或者已经不在时为空
    std::optional<Repository> shown(const std::string& url, const std::string& version, const std::string& commit) const {
        const auto r = had(place(url, !version.empty()));
        return r && r->commit == commit && r->version == version ? r : std::nullopt;
    }

private:
    static constexpr const char* kVersion = ".git/cerdr-version";

    static std::optional<Repository> had(const fs::path& root) {
        std::error_code ec;
        if (!fs::exists(root / ".git", ec)) return {};
        const Result head = git(root.string(), {"log", "-1", "--format=%H %cs"});
        const Strings parts = split(head.code == 0 ? head.out.substr(0, head.out.find('\n')) : "", ' ');
        if (parts.size() != 2) return {};
        return Repository{fs::canonical(root), parts[0], parts[1], readText((root / kVersion).string()).value_or("")};
    }
    // head 只用来知道仓库使用哪种编号
    void fetch(const std::string& url, const std::string& what, const std::string& head, const fs::path& to) const {
        std::error_code ec;
        const bool again = fs::exists(to / ".git", ec);
        const fs::path in = again ? to : cache_ / ".new";
        if (!again) {
            fs::remove_all(in, ec);  // 上次没有做完的
            fs::remove_all(to, ec);
        }
        Result r;
        if (!again) r = safely(cache_, {"init", "--quiet", std::string("--object-format=") + (head.size() == 64 ? "sha256" : "sha1"), in.string()});
        if (r.code == 0) r = safely(in, {"fetch", "--quiet", "--no-tags", "--depth", "1", "--", expandHome(url), what});
        if (r.code == 0) r = safely(in, {"reset", "--quiet", "--hard", "FETCH_HEAD"});
        if (r.code != 0) {
            if (!again) fs::remove_all(in, ec);
            throw failed(url, r);
        }
        if (!again) fs::rename(in, to);
    }
    static Result safely(const fs::path& folder, const Strings& what) {
        // 只允许这几种方式：其它的写法能让 git 执行命令
        Strings args{"-c", "gc.autoDetach=false", "-c", "protocol.allow=never"};
        for (const char* way : {"https", "ssh", "file"}) args.insert(args.end(), {"-c", std::string("protocol.") + way + ".allow=always"});
        args.insert(args.end(), what.begin(), what.end());
        return git(folder.string(), args);
    }
    static Failure failed(const std::string& url, const Result& r) { return {"failed", say("不能取得 {}：{}", url, reason(r))}; }
    fs::path place(const std::string& url, bool released) const {
        return cache_ / (std::to_string(std::hash<std::string>{}(url)) + (released ? "-released" : ""));
    }

    fs::path cache_;
    bool cached_;
    std::map<std::pair<std::string, bool>, Repository> seen_;
    std::map<std::string, Remote> remotes_;
};

// 仓库中的一个目录。链接可能指向仓库外面
fs::path inside(const Repository& r, const From& from) {
    const fs::path found = fs::weakly_canonical(r.root / from.folder);
    if (!(found.string() + "/").starts_with(r.root.string() + "/")) throw Failure("failed", say("{} 中的子目录不在仓库里", from.whole()));
    return found;
}

// 只有它自己的内容变了，这个编号才变
std::string treeOf(const Repository& r, const std::string& folder) {
    const Result found = git(r.root.string(), {"rev-parse", "HEAD:" + folder});
    return found.code == 0 ? found.out.substr(0, found.out.find('\n')) : "";
}

Json written(const Repository& r, const From& from) {
    Json out{{"from", from.whole()}, {"commit", r.commit}, {"date", r.date}, {"tree", treeOf(r, from.folder)}};
    if (!r.version.empty()) out["version"] = r.version;  // 以后跟着稳定版更新
    return out;
}

// 有 mod.json 或者 layout.json 的目录，里面的不再找
void find(const fs::path& folder, int deeper, std::vector<std::pair<std::string, fs::path>>& out) {
    std::error_code ec;
    const auto before = out.size();
    for (const char* kind : {"mod", "layout"})
        if (fs::is_regular_file(folder / fileOf(kind), ec)) out.emplace_back(kind, folder);
    if (out.size() != before || deeper == 0) return;
    std::vector<fs::path> more;
    for (const auto& e : fs::directory_iterator(folder, ec))
        if (!e.is_symlink(ec) && e.is_directory(ec) && !e.path().filename().string().starts_with('.')) more.push_back(e.path());
    std::ranges::sort(more);
    for (const fs::path& m : more) find(m, deeper - 1, out);
}

// layout 的名称是它的目录名，在根上时是仓库的名称
std::string nameOf(const From& from) {
    std::string name = fs::path(from.folder.empty() ? from.url : from.folder).filename().string();
    if (from.folder.empty() && name.ends_with(".git")) name.resize(name.size() - 4);
    return name;
}

// ---- 安装 ----

void record(const fs::path& folder, const Json& source) {
    if (const std::string wrong = writeText((folder / kSource).string(), source.dump(2) + "\n"); !wrong.empty()) throw Failure("failed", wrong);
}

void install(const Place& at, const fs::path& content, const Json& source) {
    std::error_code ec;
    fs::create_directories(at.folder);
    fs::remove_all(at.fresh(), ec);  // 上次没有做完的
    fs::create_directory(at.fresh());
    for (const auto& e : fs::directory_iterator(content))
        if (e.path().filename() != ".git" && e.path().filename() != kSource)  // 后者可能是链接，写入时会改到别处
            fs::copy(e.path(), at.fresh() / e.path().filename(), fs::copy_options::recursive | fs::copy_options::copy_symlinks);
    record(at.fresh(), source);
    const bool had = there(at.now());
    if (had) {
        fs::remove_all(at.old());
        fs::rename(at.now(), at.old());
    }
    fs::rename(at.fresh(), at.now(), ec);
    if (!ec) return;
    const std::string wrong = ec.message();
    if (had) fs::rename(at.old(), at.now(), ec);
    throw Failure("failed", wrong);
}

// 与已经安装的比较：new 没有安装，same 相同，update 有更新，switch 一个是稳定版，另一个跟着分支，
// other 有同名的，但不是从这里取得的
std::string stateOf(const Place& at, const Json& source) {
    if (!there(at.now())) return "new";
    const Json had = sourceOf(at.now());
    if (had.is_null()) return "other";
    const bool here = text(had, "from") == text(source, "from");
    if (here && text(had, "version").empty() != text(source, "version").empty()) return "switch";
    if (text(had, "tree") == text(source, "tree")) return "same";
    return here ? "update" : "other";
}

// 同名的单个文件不能与目录同时存在
std::string clash(const Place& at) {
    const fs::path file = at.folder / (at.id + ".json");
    return at.kind == "layout" && there(file) ? say("已经有 {}，要先给它改名", file.string()) : "";
}

Json look(const Json& p) {
    Repositories repositories(p);
    Json out{{"found", Json::array()}, {"failed", Json::array()}, {"sources", Json::array()}};
    for (const Json& given : p.at("from")) {
        try {
            const From where(text(given, "from"));
            if (!flag(p, "cached")) {
                const Remote& now = repositories.ask(where.url);
                out["sources"].push_back({{"from", given["from"]}, {"version", now.version}, {"branch", now.branch}});
            }
            const Repository& r = repositories.get(where.url, flag(given, "latest"));
            std::vector<std::pair<std::string, fs::path>> all;
            find(inside(r, where), kDeepest, all);
            if (all.empty()) throw Failure("failed", say("{} 中没有 mod 和 layout", where.whole()));
            for (const auto& [kind, folder] : all) {
                From from = where;
                from.folder = folder == r.root ? "" : folder.lexically_relative(r.root).string();
                Json one = described(folder, folder / fileOf(kind), kind, nameOf(from));
                one.update(written(r, from));
                try {
                    const Place at(p, kind, text(one, "id"));
                    one["state"] = stateOf(at, one);
                    if (const std::string wrong = clash(at); !wrong.empty()) one["problem"] = wrong;
                } catch (const Failure& e) {
                    one["state"] = "new";
                    one["problem"] = e.what();
                }
                out["found"].push_back(one);
            }
        } catch (const std::exception& e) {
            out["failed"].push_back(given);
            out["failed"].back()["message"] = e.what();
        }
    }
    return out;
}

// 一个失败不影响其余的
Json installAll(const Json& p) {
    Repositories repositories(p);
    Json done{{"installed", Json::array()}, {"failed", Json::array()}};
    for (const Json& i : p.at("items")) {
        const Json name{{"kind", text(i, "kind")}, {"id", text(i, "id")}};
        try {
            const Place at(p, text(i, "kind"), text(i, "id"));
            const From from(text(i, "from"));
            const auto r = repositories.shown(from.url, text(i, "version"), text(i, "commit"));
            if (!r) throw Failure("changed", say("仓库里的内容又变了，请重新查看"));
            const fs::path content = inside(*r, from);
            const Json about = described(content, content / fileOf(at.kind), at.kind, nameOf(from));
            if (text(about, "id") != at.id) throw Failure("failed", say("{} 中的 mod 不是 {}", from.whole(), at.id));
            for (const std::string& wrong : {text(about, "problem"), clash(at)})
                if (!wrong.empty()) throw Failure("failed", wrong);
            const Json source = written(*r, from);
            // 换成跟着另一种，而内容相同：只改记录，原来的上一版还在
            if (stateOf(at, source) == "switch" && text(sourceOf(at.now()), "tree") == text(source, "tree")) record(at.now(), source);
            else install(at, content, source);
            done["installed"].push_back(name);
        } catch (const std::exception& e) {
            done["failed"].push_back(name);
            done["failed"].back()["message"] = e.what();
        }
    }
    return done;
}

// layout 缺少的 mod：地址是 layout 写的，因此取得现在的稳定版。用户自己放的同名 mod 不能换掉
Json installMissing(const Json& p) {
    Repositories repositories(p);
    Json done{{"installed", Json::array()}, {"failed", Json::array()}};
    for (const Json& m : p.at("mods")) {
        const std::string id = text(m, "mod");
        try {
            const Place at(p, "mod", id);
            const From from(text(m, "from"));
            if (there(at.now()) && sourceOf(at.now()).is_null()) throw Failure("exists", say("已经有 {}", at.now().string()));
            const Repository& r = repositories.get(from.url, false);
            const fs::path content = inside(r, from);
            std::error_code ec;
            if (!fs::exists(content / "mod.json", ec)) throw Failure("failed", say("{} 中没有 mod.json", from.whole()));
            const Json about = described(content, content / "mod.json", "mod", id);
            if (text(about, "id") != id) throw Failure("failed", say("{} 中的 mod 不是 {}", from.whole(), id));
            if (const std::string wrong = text(about, "problem"); !wrong.empty()) throw Failure("failed", wrong);
            install(at, content, written(r, from));
            done["installed"].push_back(id);
        } catch (const std::exception& e) {
            done["failed"].push_back({{"mod", id}, {"message", e.what()}});
        }
    }
    return done;
}

// ---- 已经安装的 ----

Json list(const Json& p) {
    Json out = Json::array();
    for (const char* kind : {"mod", "layout"}) {
        std::error_code ec;
        std::vector<fs::path> all;
        for (const auto& e : fs::directory_iterator(Place(p, kind, "x").folder, ec))
            if (!e.path().filename().string().starts_with('.')) all.push_back(e.path());
        std::ranges::sort(all);
        for (const fs::path& f : all) {
            const bool folder = fs::is_directory(f, ec);
            const fs::path file = folder ? f / fileOf(kind) : f;
            if (folder ? !fs::exists(file, ec) : std::string(kind) == "mod" || f.extension() != ".json") continue;
            const Place at(p, kind, folder ? f.filename().string() : f.stem().string());
            Json one = described(f, file, kind, at.id);
            one["id"] = at.id;  // mod.json 中写错时，也按目录名
            const Json source = folder ? sourceOf(f) : Json();
            if (!source.is_null()) one.update(source);
            if (folder && there(at.old())) {
                const Json before = sourceOf(at.old()), about = described(at.old(), at.old() / fileOf(kind), kind, at.id);
                one["previous"] = {{"date", text(before, "date")}, {"problem", text(about, "problem")}};
            }
            out.push_back(one);
        }
    }
    return {{"packages", out}};
}

Json swap(const Json& p) {
    const Place at(p, text(p, "kind"), text(p, "id"));
    if (!there(at.now()) || !there(at.old())) throw Failure("failed", say("没有留下 {} 的上一版", at.id));
    const Json about = described(at.old(), at.old() / fileOf(at.kind), at.kind, at.id);
    if (const std::string wrong = text(about, "problem"); !wrong.empty()) throw Failure("failed", wrong);
    fs::remove_all(at.fresh());
    fs::rename(at.now(), at.fresh());
    fs::rename(at.old(), at.now());
    fs::rename(at.fresh(), at.old());
    return Json::object();
}

Json remove(const Json& p) {
    const Place at(p, text(p, "kind"), text(p, "id"));
    if (sourceOf(at.now()).is_null()) throw Failure("failed", say("{} 不是在这里安装的，请自己删除", at.id));
    fs::remove_all(at.fresh());
    fs::rename(at.now(), at.fresh());  // 先换掉名字，不会有人看到删了一半的
    fs::remove_all(at.fresh());
    fs::remove_all(at.old());
    return Json::object();
}

}  // namespace

Json packageJob(const Json& p) {
    // 没有终端可以输入密码，也不弹出窗口询问
    ::setenv("GIT_TERMINAL_PROMPT", "0", 1);
    ::setenv("GIT_ASKPASS", "true", 1);
    ::setenv("GIT_SSH_COMMAND", "ssh -oBatchMode=yes", 0);
    const std::string what = text(p, "do");
    if (what == "package.list") return list(p);
    if (what == "package.look") return look(p);
    if (what == "package.install") return installAll(p);
    if (what == "package.missing") return installMissing(p);
    return what == "package.swap" ? swap(p) : remove(p);
}

}  // namespace cerdr
