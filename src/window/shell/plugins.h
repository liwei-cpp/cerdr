// mod 的 C++ 部分：Qt 标准的 QML 模块，放在 mod 目录中，由 mod.json 的 plugin 指定，由 Qt 加载并检查版本。
// 一个程序中同一个动态库只能加载一次，更新后要重新打开窗口才生效。
#pragma once
#include <QString>

struct ModInfo;
class QQmlEngine;

namespace plugins {

// 加载 mod 之前调用，让 Qt 能找到它的模块。返回错误说明，成功时为空
QString prepare(QQmlEngine* engine, const ModInfo& mod);
// 加载失败时，补充说明用户该做什么。problem 是 Qt 给出的错误
QString explain(const ModInfo& mod, const QString& problem);
// 正在使用的动态库是否比磁盘上的旧
bool outdated(const ModInfo& mod);

}  // namespace plugins
