// 替 mod 保存粘贴的图片，由 documents 在工作线程中调用。
#pragma once
#include "server/json.h"

namespace cerdr {

// folder 是保存在哪个目录，没有时建立；images 的每一项有 type（扩展名），以及内容 data（base64）或者要复制的文件 from。
// 按现在的时间取名，已经有同名的加编号，不覆盖。返回 paths。有一个不能保存时全部不留下，抛出 RequestError
Json saveImages(const Json& p);

}  // namespace cerdr
