// 把 Qt 的按键事件转换为协议中的按键名称
#pragma once
#include <QKeyEvent>
#include <QString>

struct KeyInfo {
    QString name;    // 见 src/server/key_names.inc
    uint base = 0;   // 不按 Shift 时的字符
};

KeyInfo keyInfo(const QKeyEvent& e);
