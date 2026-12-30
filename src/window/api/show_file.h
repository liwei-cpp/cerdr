// 在系统的文件管理器中显示一个文件，与浏览器的“在文件夹中显示”相同。
#pragma once
#include <QString>

// 选中这个文件；它不存在时只打开所在的目录，这个目录也不存在时打开再上一层
void showFile(const QString& path);
