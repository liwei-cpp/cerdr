import QtQuick
import Cerdr

// 一个状态怎样写、用什么颜色。status 是面板、工作区、终端或者 agent 的
QtObject {
    id: root

    property var status: ({})
    readonly property bool busy: status.urgency > 0 || status.state === "working"

    // 例如“等你许可”“工作中 40%”，没有状态时为空
    readonly property string name: {
        switch (status.state) {
        case "blocked":
            return ({ permission: qsTr("等你许可"), question: qsTr("等你回答"), auth: qsTr("等你登录") })[status.kind] || qsTr("等你处理")
        case "working": return status.progress >= 0 ? qsTr("工作中 %1%").arg(status.progress) : qsTr("工作中")
        case "done": return qsTr("已完成")
        case "error": return qsTr("出错")
        case "interrupted": return qsTr("被中断")
        case "idle": return qsTr("空闲")
        case "notice": return qsTr("有通知")
        case "ended": return qsTr("已结束")
        case "unusable": return qsTr("无法使用")
        }
        return ""
    }
    // 例如“2 分钟”。不到一分钟、不需要处理也不在工作时为空
    readonly property string elapsed: {
        const minutes = busy ? Math.floor((now - status.since) / 60000) : 0
        return minutes < 1 ? "" : minutes < 60 ? qsTr("%1 分钟").arg(minutes) : qsTr("%1 小时").arg(Math.floor(minutes / 60))
    }
    // 不需要用户处理，也不在工作时是透明的
    readonly property color color: {
        const theme = Cerdr.theme
        return ({ error: theme.error, unusable: theme.error, done: theme.done, working: theme.working })[status.state]
               ?? (status.urgency > 0 ? theme.waiting : "transparent")
    }

    property real now: Date.now()
    onStatusChanged: now = Date.now()
    readonly property Timer clock: Timer {
        interval: 15000
        repeat: true
        running: root.busy
        onTriggered: root.now = Date.now()
    }
}
