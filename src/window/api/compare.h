// 比较两段文字，给出从一段变成另一段的改动。
#pragma once
#include <QString>

// 按行比较，结果与 git diff 中 @@ 开头的各段格式相同，前后各带 3 行没有改动的内容。相同时为空
QString compareLines(const QString& before, const QString& after);
