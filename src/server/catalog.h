// 登记功能、mod、layout、触发规则和设置。文件有变化时重新读取，并通知窗口。
#pragma once
#include <uv.h>

#include <functional>
#include <map>
#include <string>

#include "server/catalog_files.h"
#include "server/hub.h"
#include "server/uv_handle.h"

namespace cerdr {

class Catalog {
public:
    // stateFile 记录 mod 的安装顺序和最近使用的 mod
    Catalog(uv_loop_t* loop, Hub& hub, CatalogDirs dirs, std::string stateFile);
    const CatalogData& data() const { return data_; }
    bool safe() const { return safe_; }  // 只使用自带的内容
    void onChanged(std::function<void()> f) { listeners_.push_back(std::move(f)); }

private:
    void setSafe(bool safe);
    void reload();
    void apply(CatalogData data);
    void watch();
    void changed();
    void use(const std::string& mod);
    void saveState() const;
    void announce(const Json& before);
    Json describe() const;

    uv_loop_t* loop_;
    Hub& hub_;
    const CatalogDirs dirs_;
    const std::string stateFile_;
    CatalogData data_;
    std::vector<Recent> recent_;
    bool safe_ = false, reading_ = false, again_ = false;
    std::map<CatalogData::Folder, Handle<uv_fs_event_t>> watches_;
    Handle<uv_timer_t> delay_;
    std::vector<std::function<void()>> listeners_;
};

}  // namespace cerdr
