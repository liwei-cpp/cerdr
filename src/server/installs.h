// 安装 layout 用到、但是没有安装的 mod。只在用户同意以后由窗口请求，从 layout 写明的地方取得。
#pragma once
#include "server/background.h"
#include "server/catalog.h"
#include "server/hub.h"

namespace cerdr {

class Installs {
public:
    Installs(Hub& hub, const Catalog& catalog);

private:
    Turns turns_;  // 依次进行，两个窗口可能同时要求安装同一个
};

}  // namespace cerdr
