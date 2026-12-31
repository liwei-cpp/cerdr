// 登记功能、mod、layout、触发规则和设置。文件有变化时重新读取，并通知窗口。
#pragma once
#include <uv.h>

#include <functional>
#include <map>
#include <string>

#include "server/catalog_data.h"
#include "server/choices.h"
#include "server/hub.h"
#include "server/uv_handle.h"

namespace cerdr {

class Catalog {
public:
    // stateFile 记录 mod 的安装顺序和用户的选择
    Catalog(uv_loop_t* loop, Hub& hub, CatalogDirs dirs, std::string stateFile);
    const CatalogData& data() const { return data_; }
    const CatalogDirs& dirs() const { return dirs_; }
    const Choices& choices() const { return choices_; }
    // 与 choices().choose 相同，不能使用时抛出 RequestError
    const Mod& choose(const std::string& function, const std::string& mod) const;
    bool safe() const { return safe_; }  // 只使用自带的内容
    std::string worktreeFolder() const;  // 在哪里新建 git worktree
    // 用户调整了面板的摆放：保存下来，以后照此摆放；或者恢复成 layout 写的样子
    void adjust(const Arrangement& workspace);
    void restoreLayout();
    void onChanged(std::function<void()> f) { listeners_.push_back(std::move(f)); }
    // 现在就重新读取文件，读完以后调用 then。刚刚改过文件、需要知道结果时使用
    void refresh(std::function<void()> then);
    // 与其它错误一起告诉用户。about 相同的只留最后一条，what 为空表示已经好了
    void warn(const std::string& about, const std::string& what);

private:
    void setSafe(bool safe);
    void reload();
    void apply(CatalogData data);
    void watch();
    void reloadAfter(std::uint64_t ms);
    void failed(const Request& r);
    void useLayout(const Request& r);
    bool useLanguage(const std::string& language);
    void setSetting(const Request& r);
    void writeSetting(const Request& r, const std::string& name, const Json& value);
    void setOption(const Request& r);
    // 在工作线程中修改文件，生效以后应答 ok。write 返回错误说明，成功时为空
    void writeFile(const Request& r, std::function<std::string()> write, Json ok = Json::object());
    void saveLayout(const Request& r);
    void saveState() const;
    void announce(const Json& before);
    Json describe() const;

    uv_loop_t* loop_;
    Hub& hub_;
    CatalogDirs dirs_;
    const std::string stateFile_;
    CatalogData data_;
    Choices choices_{data_};
    std::map<std::string, std::string> warnings_;
    bool safe_ = false, reading_ = false, again_ = false;
    std::map<CatalogData::Folder, Handle<uv_fs_event_t>> watches_;
    Handle<uv_timer_t> delay_;
    std::vector<std::function<void()>> listeners_, waiting_;  // waiting_：等待下一次读取的
};

}  // namespace cerdr
