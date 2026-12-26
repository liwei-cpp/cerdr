#include "compare.h"

#include <QHash>
#include <QList>
#include <QStringView>
#include <algorithm>
#include <vector>

namespace {

constexpr int kContext = 3;
// 差别超过这么多行时不再寻找最少的改动，中间部分整个当作换掉。时间和内存都随它的平方增加
constexpr int kMaxSteps = 3000;

struct Text {
    QList<QStringView> lines;
    bool complete = true;  // 最后一行有换行
};

Text split(const QString& s) {
    Text t;
    const QStringView all(s);
    for (qsizetype at = 0; at < all.size();) {
        const qsizetype end = all.indexOf(u'\n', at);
        t.complete = end >= 0;
        t.lines.append(all.mid(at, (end < 0 ? all.size() : end) - at));
        at = end < 0 ? all.size() : end + 1;
    }
    return t;
}

// 各行是否删除、是否增加
struct Marks {
    std::vector<char> removed, added;
};

// Myers 的算法，a 和 b 是各行的编号，相同的行编号相同。找出最少的删除和增加
void compare(const std::vector<int>& a, const std::vector<int>& b, int from, Marks& marks) {
    const int n = static_cast<int>(a.size()), m = static_cast<int>(b.size()), most = std::min(n + m, kMaxSteps);
    // furthest[k] 是在 x - y = k 的斜线上到达的最远的 x。history 中是每一步之前的内容，用来往回找
    std::vector<int> furthest(2 * most + 3, 0);
    std::vector<std::vector<int>> history;
    const auto at = [most](int k) { return k + most + 1; };
    int steps = -1;
    for (int d = 0; d <= most && steps < 0; ++d) {
        history.emplace_back(furthest.begin() + at(-d) - 1, furthest.begin() + at(d) + 2);
        for (int k = -d; k <= d; k += 2) {
            const bool down = k == -d || (k != d && furthest[at(k - 1)] < furthest[at(k + 1)]);
            int x = down ? furthest[at(k + 1)] : furthest[at(k - 1)] + 1;
            while (x < n && x - k < m && x - k >= 0 && a[x] == b[x - k]) ++x;
            furthest[at(k)] = x;
            if (x >= n && x - k >= m) {
                steps = d;
                break;
            }
        }
    }
    if (steps < 0) {
        std::fill_n(marks.removed.begin() + from, n, 1);
        std::fill_n(marks.added.begin() + from, m, 1);
        return;
    }
    int x = n, y = m;
    for (int d = steps; d > 0; --d) {
        const std::vector<int>& was = history[d];
        const auto reached = [&](int k) { return was[k + d + 1]; };
        const int k = x - y;
        const bool down = k == -d || (k != d && reached(k - 1) < reached(k + 1));
        x = down ? reached(k + 1) : reached(k - 1);
        y = x - (down ? k + 1 : k - 1);
        if (down)
            marks.added[from + y] = 1;
        else
            marks.removed[from + x] = 1;
    }
}

}  // namespace

QString compareLines(const QString& before, const QString& after) {
    const Text old = split(before), now = split(after);
    QHash<QStringView, int> ids;
    const auto number = [&](const Text& t) {
        std::vector<int> all;
        all.reserve(t.lines.size());
        for (qsizetype i = 0; i < t.lines.size(); ++i) {
            const auto it = ids.constFind(t.lines[i]);
            const int id = it != ids.constEnd() ? *it : *ids.insert(t.lines[i], static_cast<int>(ids.size()));
            // 最后一行有没有换行也算改动
            all.push_back(i + 1 == t.lines.size() && !t.complete ? -1 - id : id);
        }
        return all;
    };
    std::vector<int> a = number(old), b = number(now);
    Marks marks{std::vector<char>(a.size(), 0), std::vector<char>(b.size(), 0)};
    // 开头和结尾相同的部分不必比较
    const auto start = std::ranges::mismatch(a, b).in1 - a.begin();
    auto endA = a.size(), endB = b.size();
    while (endA > static_cast<std::size_t>(start) && endB > static_cast<std::size_t>(start) && a[endA - 1] == b[endB - 1]) --endA, --endB;
    compare({a.begin() + start, a.begin() + endA}, {b.begin() + start, b.begin() + endB}, static_cast<int>(start), marks);

    // 每一行：符号，两边的行号（从 0 开始）
    struct Row {
        char sign;
        int x, y;
    };
    std::vector<Row> rows;
    const int n = static_cast<int>(a.size()), m = static_cast<int>(b.size());
    for (int x = 0, y = 0; x < n || y < m;) {
        if (x < n && marks.removed[x]) rows.push_back({'-', x++, y});
        else if (y < m && marks.added[y]) rows.push_back({'+', x, y++});
        else rows.push_back({' ', x++, y++});
    }
    QString out;
    const int count = static_cast<int>(rows.size());
    const auto nextChange = [&](int i) {
        while (i < count && rows[i].sign == ' ') ++i;
        return i;
    };
    for (int i = nextChange(0); i < count;) {
        const int first = std::max(0, i - kContext);
        int last = i;  // 这一段中最后一处改动。中间没有改动的部分较短时连在一起
        for (int next = i; next < count && next - last <= 2 * kContext + 1; next = nextChange(next + 1)) last = next;
        const int end = std::min(count, last + kContext + 1);
        int removed = 0, added = 0;
        for (int k = first; k < end; ++k) {
            removed += rows[k].sign != '+';
            added += rows[k].sign != '-';
        }
        out += QStringLiteral("@@ -%1,%2 +%3,%4 @@\n").arg(rows[first].x + (removed > 0)).arg(removed).arg(rows[first].y + (added > 0)).arg(added);
        for (int k = first; k < end; ++k) {
            const Row& r = rows[k];
            const bool fromNow = r.sign == '+';
            out += QLatin1Char(r.sign);
            out += fromNow ? now.lines[r.y] : old.lines[r.x];
            out += u'\n';
            const bool ends = fromNow ? !now.complete && r.y + 1 == m : !old.complete && r.x + 1 == n;
            if (ends) out += QLatin1String("\\ No newline at end of file\n");
        }
        i = nextChange(end);
    }
    return out;
}
