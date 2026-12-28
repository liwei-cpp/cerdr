// 面板的状态。列表、标题栏等都只看它，不区分其中是终端还是别的 mod。
// 有哪些状态、由谁设置，见 docs/mod-design.md 第 4 节“面板的状态”。
#pragma once
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <algorithm>
#include <utility>

struct Status {
    QString state;     // 没有报告时为空
    QString kind;      // blocked 时在等什么：permission、question、auth，或为空
    QString text;      // 说明，例如请用户做的事，或者不能用的原因
    int progress = -1;  // 0 到 100，-1 表示未知
    double since = 0;  // 进入这个状态的时间，与 Date.now() 相同。0 表示由 cerdr 填写
    int urgency = 0;   // 大于 0 表示需要用户处理，越大越紧急

    bool operator==(const Status&) const = default;

    static int urgencyOf(const QString& state) {
        return state == "blocked" ? 4 : state == "error" ? 3 : state == "done" || state == "interrupted" ? 2 : state == "notice" ? 1 : 0;
    }
    // 由 cerdr 设置的，时间另外填写
    static Status of(const QString& state, const QString& text) { return {state, {}, text, -1, 0, urgencyOf(state)}; }
    // 工作区里有几个面板时，显示最大的那个：先看需不需要处理，再看有没有在做事。不能用的不代表整个工作区
    std::pair<int, int> weight() const {
        return {urgency, state == "working" ? 3 : state == "unusable" ? 0 : state.isEmpty() ? 1 : 2};
    }
    // mod 报告的内容，没有写清楚的按没有报告处理。unusable 只由 cerdr 设置
    static Status reported(const QVariantMap& m) {
        static const QStringList known{"idle", "working", "blocked", "done", "error", "interrupted", "notice", "ended"};
        Status s;
        if (s.state = m["state"].toString(); !known.contains(s.state)) return {};
        s.kind = m["kind"].toString();
        s.text = m["text"].toString().left(200);
        s.since = std::max(0.0, m["since"].toDouble());
        if (bool ok = false; m.contains("progress"))
            if (const int n = m["progress"].toInt(&ok); ok) s.progress = std::clamp(n, -1, 100);
        s.urgency = urgencyOf(s.state);
        return s;
    }
    QVariantMap toMap() const {
        return {{"state", state}, {"kind", kind}, {"text", text}, {"progress", progress}, {"since", since}, {"urgency", urgency}};
    }
};
