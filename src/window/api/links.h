// 在一段文字中找出某个位置上的网址或文件路径，供终端中的点击使用。
#pragma once
#include <QString>

struct Link {
    QString url, path;  // 两者至多有一个
    int line = 0;       // 路径后面写明的行号，没有时为 0
    bool isEmpty() const { return url.isEmpty() && path.isEmpty(); }
};

// 相对路径以 folder 为准
Link findLink(const QString& text, qsizetype position, const QString& folder);
