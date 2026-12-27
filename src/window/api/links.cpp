#include "links.h"

#include <QDir>
#include <QRegularExpression>
#include <QUrl>

namespace {

// 包含 position 的那一处匹配，from 是它的开头
QString matchAt(const QRegularExpression& pattern, const QString& text, qsizetype position, qsizetype& from) {
    for (auto it = pattern.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        if (m.capturedStart() > position || position >= m.capturedEnd()) continue;
        from = m.capturedStart();
        return m.captured();
    }
    return {};
}

// 句子的标点不属于网址；括号只在成对时保留，例如维基百科的网址
QString trimmed(QString s) {
    while (!s.isEmpty()) {
        const QChar c = s.back();
        const bool unpaired = (c == ')' && s.count('(') < s.count(')')) || (c == ']' && s.count('[') < s.count(']'));
        if (!unpaired && !QStringLiteral(".,;:!?").contains(c)) break;
        s.chop(1);
    }
    return s;
}

}  // namespace

Link findLink(const QString& text, qsizetype position, const QString& folder) {
    static const QRegularExpression url(R"((?:https?|file)://[^\s<>"'`，。；、）」》”]+)");
    static const QRegularExpression path(R"([^\s<>"'`|()\[\]{}，。；：、（）「」《》“”]+)");
    static const QRegularExpression numbered(R"(^(.+?):(\d+)(?::\d+)?:?$)");
    static const QRegularExpression named(R"(^[^/].*\.[A-Za-z][A-Za-z0-9]{0,9}$)");

    Link link;
    QString found = trimmed(matchAt(url, text, position, link.from));
    link.size = found.size();
    if (found.startsWith("file://")) link.path = QUrl(found).toLocalFile();
    else link.url = found;
    if (!found.isEmpty()) return link;

    found = matchAt(path, text, position, link.from);
    link.size = trimmed(found).size();
    if (const auto m = numbered.match(found); m.hasMatch()) {
        found = m.captured(1);
        link.line = m.captured(2).toInt();
    }
    found = trimmed(found);
    // 普通的文字不算：要么含有 /，要么像文件名
    if (!(found.contains('/') && found != "/") && !named.match(found).hasMatch()) return {};
    if (found.startsWith("~/")) found = QDir::homePath() + found.mid(1);
    link.path = QDir::cleanPath(QDir::isAbsolutePath(found) ? found : folder + '/' + found);
    return link;
}
