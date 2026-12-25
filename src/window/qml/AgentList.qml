import QtQuick

// 左侧的 agent 列表。只使用 terminals 提供的内容和下面的信号，
// 以便加载 mod 的机制完成后改为一个可以替换的 mod。
Rectangle {
    id: root

    required property var terminals
    property string editing: ""  // 正在改名的终端
    property real now: Date.now()

    signal createRequested()
    signal closeRequested(string term)

    readonly property var places: {
        const y = {}
        let next = 0
        for (const t of terminals.order) {
            y[t] = next
            next += rowHeight(terminals.infos[t])
        }
        return { y: y, height: next }
    }

    function rowHeight(info) { return terminals.urgency(info) > 0 ? 72 : 52 }
    function stateColor(info) {
        const s = info.status ? info.status.state : ""
        return s === "blocked" ? "#e5a03c" : s === "error" ? "#e06060" : s === "done" ? "#6cbf6c"
             : s === "working" ? "#5b9dd9" : info.notice ? "#e5a03c" : "transparent"
    }
    function stateText(info) {
        if (info.exit !== undefined) return qsTr("已结束")
        if (!info.status) return info.notice ? qsTr("有通知") : ""
        const s = info.status
        switch (s.state) {
        case "blocked": return ({ permission: qsTr("等你许可"), question: qsTr("等你回答"), auth: qsTr("等你登录") })[s.kind]
                               || qsTr("等你处理")
        case "working": return s.progress >= 0 ? qsTr("工作中 %1%").arg(s.progress) : qsTr("工作中")
        case "done": return qsTr("已完成")
        case "error": return qsTr("出错")
        }
        return qsTr("空闲")
    }
    function elapsed(info) {
        const minutes = Math.floor((now - terminals.since(info)) / 60000)
        if (minutes < 1 || (terminals.urgency(info) === 0 && !(info.status && info.status.state === "working"))) return ""
        return " " + (minutes < 60 ? qsTr("%1 分钟").arg(minutes) : qsTr("%1 小时").arg(Math.floor(minutes / 60)))
    }

    color: "#252526"

    Timer {
        interval: 15000
        repeat: true
        running: root.visible
        onTriggered: root.now = Date.now()
    }

    Flickable {
        anchors { left: parent.left; right: parent.right; top: parent.top; bottom: footer.top }
        contentHeight: root.places.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Repeater {
            model: root.terminals.list
            Rectangle {
                id: row
                required property string term
                readonly property var info: root.terminals.infos[term] || ({})
                readonly property bool current: root.terminals.current === term
                readonly property bool waiting: root.terminals.urgency(info) > 0
                objectName: "row-" + term
                width: root.width
                height: root.rowHeight(info)
                y: root.places.y[term] || 0
                color: current ? "#3a3d41" : mouse.hovered ? "#2d2e30" : "transparent"
                Behavior on y { NumberAnimation { duration: 120 } }

                HoverHandler { id: mouse }
                TapHandler {
                    onTapped: root.terminals.select(row.term)
                    onDoubleTapped: root.editing = row.term
                }

                Rectangle {
                    x: 12; y: 14
                    width: 9; height: 9; radius: 4.5
                    color: root.stateColor(row.info)
                    border { width: color.a > 0 ? 0 : 1; color: "#707070" }
                }
                Text {
                    id: title
                    visible: !edit.visible
                    anchors { left: parent.left; leftMargin: 30; right: status.left; rightMargin: 8 }
                    y: 6
                    height: 22
                    verticalAlignment: Text.AlignVCenter
                    font.pixelSize: 14
                    text: row.info.term ? root.terminals.name(row.info) : ""
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: row.waiting || row.current ? "#ffffff" : "#cccccc"
                    font.bold: row.waiting
                }
                TextInput {
                    id: edit
                    visible: root.editing === row.term
                    anchors { left: title.left; right: parent.right; rightMargin: 12; baseline: title.baseline }
                    color: "#ffffff"
                    font.pixelSize: 14
                    clip: true
                    onVisibleChanged: if (visible) {
                        text = row.info.name
                        forceActiveFocus()
                        selectAll()
                    }
                    onActiveFocusChanged: if (!activeFocus && visible) root.editing = ""
                    Keys.onEscapePressed: root.editing = ""
                    onAccepted: {
                        root.terminals.rename(row.term, text)
                        root.editing = ""
                    }
                }
                Text {
                    id: status
                    visible: !edit.visible
                    anchors { right: parent.right; rightMargin: 12; baseline: title.baseline }
                    text: mouse.hovered ? "✕" : root.stateText(row.info) + root.elapsed(row.info)
                    color: row.waiting && !mouse.hovered ? root.stateColor(row.info) : "#9a9a9a"
                    font.pixelSize: 12
                    TapHandler {
                        margin: 8
                        gesturePolicy: TapHandler.ReleaseWithinBounds
                        onTapped: root.closeRequested(row.term)
                    }
                }
                Text {
                    anchors { left: title.left; right: parent.right; rightMargin: 12 }
                    y: 28
                    height: 18
                    text: [(row.info.cwd || "").split("/").pop() || "/", row.info.branch].filter(s => s).join("  ·  ")
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: "#8a8a8a"
                    font.pixelSize: 12
                }
                Text {
                    visible: row.waiting
                    anchors { left: title.left; right: parent.right; rightMargin: 12 }
                    y: 47
                    height: 18
                    text: (row.info.status && row.info.status.message) || (row.info.notice && row.info.notice.text) || ""
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: "#c8b48a"
                    font.pixelSize: 12
                }
            }
        }
    }

    Column {
        id: footer
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        Rectangle { width: parent.width; height: 1; color: "#3a3a3a" }
        Repeater {
            model: [
                { text: qsTr("跳到等待处理的"), keys: "Ctrl+Shift+J", on: root.terminals.waiting.some(t => t !== root.terminals.current),
                  run: () => root.terminals.selectWaiting() },
                { text: qsTr("新建"), keys: "Ctrl+Shift+N", on: true, run: () => root.createRequested() }
            ]
            Rectangle {
                id: button
                required property var modelData
                width: root.width
                height: 32
                color: area.hovered && modelData.on ? "#37373d" : "transparent"
                opacity: modelData.on ? 1 : 0.4
                HoverHandler { id: area }
                TapHandler { onTapped: if (button.modelData.on) button.modelData.run() }
                Text {
                    anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
                    text: button.modelData.text
                    color: "#d4d4d4"
                    font.pixelSize: 13
                }
                Text {
                    anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    text: button.modelData.keys
                    color: "#808080"
                    font.pixelSize: 11
                }
            }
        }
    }
}
