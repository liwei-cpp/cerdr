// 很慢，或者可能遇到没有响应的目录和网络的工作：运行 git、复制文件。在单独的进程中进行
// （cerdr-server --job <JSON>），不影响后台程序，太久时可以结束它。
#pragma once
#include <string>

#include "server/background.h"
#include "server/hub.h"

namespace cerdr {

// 在那个进程中：做 given 中的一件事，在标准输出写一行结果：{"ok":…} 或 {"err":{"code","message"}}。返回退出码
int jobMain(const std::string& given);

// 在后台程序中：开始一件工作，完成后应答 r，然后调用 done
void startJob(Hub& hub, const Request& r, const Json& job, int limitMs, Turns::Done done = [] {});

}  // namespace cerdr
