// mod 打开的文本文件：读取和保存。保存时检查内容还是不是读取时的，不覆盖别人的改动。
// 也查看文件有没有变化，终端里提到的路径是文件还是目录，并决定 mod 自己的文件放在哪里。
// 粘贴的图片由 image_files 保存。
//
// 文件可能在没有响应的网络盘上，因此全部在工作线程中进行。
#pragma once
#include <uv.h>

#include "server/hub.h"

namespace cerdr {

class Documents {
public:
    Documents(uv_loop_t* loop, Hub& hub);

private:
    void run(const Request& r, Json (*work)(const Json& params));
    uv_loop_t* loop_;
};

}  // namespace cerdr
