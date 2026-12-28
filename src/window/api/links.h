// 在一段文字中找出网址和文件路径，供终端中的点击使用。
#pragma once
#include <QString>
#include <QVector>

struct Link {
    QString url = {}, path = {};  // 两者至多有一个
    bool folder = false;          // path 是一个目录。由使用的人查看，这里只看文字
    int line = 0;       // 路径后面写明的行号，没有时为 0
    qsizetype from = 0, size = 0;  // 在这段文字中的位置，包括行号
    bool isEmpty() const { return url.isEmpty() && path.isEmpty(); }
};

// 相对路径以 folder 为准。只看文字，因此找到的路径不一定存在
QVector<Link> findLinks(const QString& text, const QString& folder);
