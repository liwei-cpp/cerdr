// 安装、更新、退回和卸载 mod 与 layout。只在用户同意以后由窗口请求。实际的工作见 package_job
#pragma once
#include <string>

#include "server/background.h"
#include "server/catalog.h"
#include "server/hub.h"

namespace cerdr {

class Installs {
public:
    Installs(Hub& hub, const Catalog& catalog, std::string cache);  // cache 存放下载的仓库

private:
    void start(const Request& r, Json job, Turns::Done done);

    Hub& hub_;
    const Catalog& catalog_;
    std::string cache_;
    Turns turns_;  // 依次进行，两个窗口可能同时要求安装同一个
};

}  // namespace cerdr
