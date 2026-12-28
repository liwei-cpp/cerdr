#include "links.h"

#include <QDir>
#include <QRegularExpression>
#include <QUrl>
#include <algorithm>

namespace {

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

QVector<Link> findLinks(const QString& text, const QString& folder) {
    static const QRegularExpression url(R"((?:https?|file)://[^\s<>"'`，。；、）」》”]+)");
    static const QRegularExpression path(R"([^\s<>"'`|()\[\]{}，。；：、（）「」《》“”]+)");
    static const QRegularExpression numbered(R"(^(.+?):(\d+)(?::\d+(?=:|$))?(?=:|$))");  // 后面可以接着内容，例如 grep -n 的结果
    static const QRegularExpression named(R"(^[^/].*\.[A-Za-z][A-Za-z0-9]{0,9}$)");

    QVector<Link> links;
    for (auto it = url.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        const QString found = trimmed(m.captured());
        Link link{.from = m.capturedStart(), .size = found.size()};
        if (found.startsWith("file://")) link.path = QUrl(found).toLocalFile();
        else link.url = found;
        links.append(link);
    }
    const qsizetype urls = links.size();
    for (auto it = path.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        const auto inUrl = [&m](const Link& l) { return l.from < m.capturedEnd() && m.capturedStart() < l.from + l.size; };
        if (std::any_of(links.cbegin(), links.cbegin() + urls, inUrl)) continue;
        QString found = trimmed(m.captured());
        Link link{.from = m.capturedStart(), .size = found.size()};
        if (const auto n = numbered.match(found); n.hasMatch()) {
            found = n.captured(1);
            link.line = n.captured(2).toInt();
            link.size = n.capturedLength();
        }
        // 普通的文字不算：要么含有 /，要么像文件名
        if (!found.contains('/') && !named.match(found).hasMatch()) continue;
        if (found.startsWith("~/")) found = QDir::homePath() + found.mid(1);
        link.path = QDir::cleanPath(QDir::isAbsolutePath(found) ? found : folder + '/' + found);
        if (link.path == "/") continue;  // 单独的斜线通常不是路径
        links.append(link);
    }
    return links;
}
