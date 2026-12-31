#include "server/styles.h"

#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <vector>

#include "common/language.h"
#include "common/say.h"
#include "server/catalog_files.h"
#include "server/style_files.h"
#include "server/text_file.h"

namespace cerdr {
namespace {

namespace fs = std::filesystem;

// 说明在 guides/style.md，其中只有规则，不含 mod 和 layout 的作者写的内容：它们可能由别人编写，不能成为给 agent 的指示
constexpr std::string_view kMark = "<!-- cerdr: ";  // 后面的说明随界面的语言变化，因此只看这几个字
constexpr std::size_t kJobs = 20;           // 留下最近几次的说明
constexpr std::uintmax_t kIconSize = 20000;  // 更大的图标不写进说明

std::string timeName() {
    const std::time_t now = std::time(nullptr);
    std::tm t{};
    localtime_r(&now, &t);
    char name[32];
    std::strftime(name, sizeof name, "%Y%m%d-%H%M%S", &t);
    return name;
}

// dir 中一个还没有的名称，ending 是文件的后缀
fs::path newPath(const fs::path& dir, const std::string& ending = {}) {
    fs::create_directories(dir);
    const std::string name = timeName();
    fs::path p = dir / (name + ending);
    for (int i = 2; fs::exists(fs::symlink_status(p)); ++i) p = dir / (name + "-" + std::to_string(i) + ending);
    return p;
}

// 把现在的样式收起来，没有时返回 false
bool putAway(const fs::path& root, const std::string& layout, const std::string& mod) {
    const fs::path now = root / layout / mod;
    if (!fs::exists(fs::symlink_status(now))) return false;
    fs::rename(now, newPath(root / ".old" / layout / mod));
    return true;
}

void write(const fs::path& file, const std::string& content) {
    if (const std::string error = writeText(file.string(), content); !error.empty()) throw std::runtime_error(error);
}

std::string firstLine(const fs::path& file) {
    std::string line;
    std::ifstream in(file);
    std::getline(in, line);
    return line;
}

Json iconOf(const std::string& file) {
    if (file.empty()) return nullptr;
    std::error_code ec;
    Json icon{{"file", fs::path(file).filename().string()}};
    if (!file.ends_with(".svg") || fs::file_size(file, ec) > kIconSize || ec) return icon;
    std::ostringstream content;
    content << std::ifstream(file).rdbuf();
    icon["svg"] = content.str();
    return icon;
}

}  // namespace

Styles::Styles(uv_loop_t* loop, Hub& hub, Catalog& catalog) : loop_(loop), catalog_(catalog) {
    hub.onLocalRequest("style.start", [this](const Request& r) { start(r); });
    hub.onLocalRequest("style.check", [this](const Request& r) { check(r); });
    hub.onLocalRequest("style.reset", [this](const Request& r) {
        const std::string mod = modOf(r.params.at("mod")), layout = layoutOf(r);
        perform(r, [root = folder(), layout, mod] {
            if (!putAway(root, layout, mod)) throw std::runtime_error(say("没有为它选用样式"));
        }, [r] { r.ok(); });
    });
    hub.onLocalRequest("style.use", [this](const Request& r) {
        const std::string mod = modOf(r.params.at("mod")), layout = catalog_.data().layoutId, version = text(r.params, "version");
        const auto& earlier = catalog_.data().styles.at(mod).earlier;
        if (std::ranges::find(earlier, version, &ModStyle::Earlier::version) == earlier.end())
            throw RequestError("bad_request", say("没有这个以前的样式"));
        perform(r, [root = folder(), layout, mod, version] {
            const fs::path from = root / fs::path(".old") / layout / mod / version;
            if (!fs::exists(from)) throw std::runtime_error(say("没有这个以前的样式"));
            putAway(root, layout, mod);
            fs::create_directories(root / fs::path(layout));
            fs::rename(from, root / fs::path(layout) / mod);
        }, [r] { r.ok(); });
    });
}

std::string Styles::modOf(const Json& name) const {
    const std::string id = name.get<std::string>();
    if (catalog_.safe()) throw RequestError("bad_request", say("安全模式下不使用样式"));
    const Mod* m = catalog_.data().styled(id);
    if (!m) throw RequestError("no_mod", say("没有安装 {}", id));
    // 名称用作文件夹
    if (m->isEffect() || id.starts_with('.') || id.contains('/')) throw RequestError("bad_request", say("不能调整 {}", id));
    return id;
}

std::string Styles::layoutOf(const Request& r) const {
    const CatalogData& data = catalog_.data();
    const std::string id = text(r.params, "layout", data.layoutId);
    // 名称用作文件夹，因此只能是已有的
    if (id != data.layoutId && std::ranges::find(data.layouts, id, &LayoutInfo::id) == data.layouts.end())
        throw RequestError("bad_request", say("没有名为 {} 的 layout", id));
    return id;
}

void Styles::perform(const Request& r, std::function<void()> work, std::function<void()> done) {
    turns_.add([this, r, work = std::move(work), done = std::move(done)](Turns::Done next) {
        auto error = std::make_shared<std::string>();
        inBackground(
            loop_,
            [error, work] {
                try {
                    work();
                } catch (const std::exception& e) {
                    *error = e.what();
                }
            },
            [this, r, error, done, next] {
                catalog_.refresh([r, error, done, next] {
                    if (error->empty()) done();
                    else r.fail("failed", *error);
                    next();
                });
            });
    });
}

// 写好说明，应答中是要在终端里运行的命令。由窗口打开终端，与用户自己打开的相同
void Styles::start(const Request& r) {
    const CatalogData& data = catalog_.data();
    const bool fresh = flag(r.params, "fresh");
    std::vector<std::string> mods;
    for (const Json& name : r.params.at("mods")) mods.push_back(modOf(name));
    if (mods.empty()) throw RequestError("bad_request", say("没有选择 mod"));

    Json job{{"theme", data.theme}, {"layout", data.layout}, {"mods", Json::array()}, {"others", Json::array()}};
    job["layout"]["id"] = data.layoutId;
    // 公用控件和它们现在的样子，其它 mod 要与它们协调。重新做时，现在的马上要收起来
    const std::string controls = CatalogData::kControls;
    const bool asked = std::ranges::count(mods, controls);
    job["controls"] = data.controls.parts;
    for (const auto& [name, look] : data.styles.at(controls).parts.items())
        if (!(asked && fresh)) job["controls"][name]["now"] = look;
    job["fields"] = partFields();
    for (Json& field : job["fields"]) field["description"] = sayText(text(field, "description"));
    if (asked) job["mods"].push_back({{"id", controls}, {"title", data.controls.title}, {"icon", ""}, {"showsIcon", false}, {"folder", data.layoutId + "/" + controls}});
    for (const Mod& m : data.mods) {
        const ModStyle& s = data.styles.at(m.id);
        const Json about{{"id", m.id}, {"title", m.title}, {"icon", s.icon}};
        if (std::ranges::count(mods, m.id)) {
            job["mods"].push_back(about);
            job["mods"].back().update({{"folder", data.layoutId + "/" + m.id}, {"showsIcon", catalog_.choices().openable(m)}, {"options", s.options}, {"parts", m.parts}});
        } else if (!s.icon.empty() && catalog_.choices().openable(m)) {
            job["others"].push_back(about);
        }
    }
    auto file = std::make_shared<std::string>();
    const std::string rules = inLanguage(catalog_.dirs().bundled + "/guides", "style.md", currentLanguage());
    perform(r, [root = fs::path(folder()), layout = data.layoutId, fresh, job, file, rules]() mutable {
        for (Json& m : job["mods"]) {
            const std::string id = m["id"];
            m["icon"] = iconOf(m["icon"]);  // 收起来以后就不在原处了
            if (fresh) putAway(root, layout, id);
            m["earlier"] = Json::array();
            std::error_code ec;
            for (const auto& e : fs::directory_iterator(root / ".old" / layout / id, ec))
                m["earlier"].push_back(e.path().lexically_relative(root).string());
        }
        for (Json& m : job["others"]) m["icon"] = iconOf(m["icon"]);
        const auto guide = readText(rules);
        if (!guide) throw std::runtime_error(say("无法读取 {}", rules));
        if (const fs::path to = root / "CLAUDE.md"; !fs::exists(to) || firstLine(to).starts_with(kMark))
            write(to, std::string(kMark) + say("由 cerdr 写入，每次生成样式时覆盖。要自己修改时，先删除这一行") + " -->\n\n" + *guide);
        const fs::path jobs = root / ".jobs", now = newPath(jobs, ".json");
        write(now, job.dump(2, ' ', false, Json::error_handler_t::replace) + "\n");
        *file = ".jobs/" + now.filename().string();
        std::vector<fs::path> all;
        for (const auto& e : fs::directory_iterator(jobs)) all.push_back(e.path());
        std::ranges::sort(all, std::greater());
        std::error_code ec;
        for (std::size_t i = kJobs; i < all.size(); ++i) fs::remove(all[i], ec);
    }, [r, file, fresh, cwd = folder()] {
        // 命令中只有自己起的文件名。--allowedTools 可以有几个值，因此写在最后
        // 译文中也不能有单引号
        const std::string what = fresh ? say("先读 CLAUDE.md 和 {}，只读这两个，不要用命令查看目录，然后按照其中的说明做样式。", *file)
                                       : say("先读 CLAUDE.md 和 {}，只读这两个，不要用命令查看目录。用户要修改其中这几个 mod 现在的样式，问用户想怎样改。", *file);
        r.ok({{"job", *file}, {"cwd", cwd}, {"message", what},
              {"command", "claude '" + what + "' --permission-mode acceptEdits --allowedTools 'Bash(cerdr styles)' 'Bash(cerdr styles *)'"}});
    });
}

// 重新读取以后，各个 mod 用的样式和其中的问题。供写样式的人和 agent 检查
void Styles::check(const Request& r) {
    const auto answer = [this, r](const CatalogData& data) {
        Json mods = Json::array(), problems = Json::array();
        const auto add = [&](const Mod& m) {
            const ModStyle& s = data.styles.at(m.id);
            if (s.from.empty()) return;
            Json options = Json::object();
            for (const auto& [name, o] : s.options.items())
                if (o["value"] != o["default"]) options[name] = o["value"];
            mods.push_back({{"id", m.id}, {"from", s.from}, {"icon", s.icon}, {"options", options}, {"parts", s.parts}});
        };
        add(data.controls);
        for (const Mod& m : data.mods) add(m);
        for (const std::string& p : data.problems)
            if (p.starts_with(folder() + "/") || p.contains(sayText("：") + "styles" + sayText("："))) problems.push_back(p);
        r.ok({{"layout", data.layoutId}, {"current", catalog_.data().layoutId}, {"folder", folder() + "/" + data.layoutId}, {"mods", mods}, {"problems", problems}});
    };
    catalog_.refresh([this, answer, layout = layoutOf(r)] {
        if (layout == catalog_.data().layoutId) return answer(catalog_.data());
        auto other = std::make_shared<CatalogData>();  // 没有在用的，另外读取一次，不影响正在使用的
        inBackground(
            loop_, [other, layout, dirs = catalog_.dirs(), now = catalog_.data()] { *other = readCatalog(dirs, now, false, layout); },
            [answer, other] { answer(*other); });
    });
}

}  // namespace cerdr
