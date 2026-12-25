import QtQuick
import Cerdr

// 左侧的 agent 列表。只使用 Cerdr 提供的内容和下面的信号，3.2 中改为自带的 mod。
Rectangle {
    id: root

    property Terminal editing: null  // 正在改名的终端
    property real now: Date.now()

    signal createRequested()
    signal closeRequested(terminal: Terminal)

    readonly property var places: {
        const y = {}
        let next = 0
        for (const t of Cerdr.terminals.order) {
            y[t.address] = next
            next += rowHeight(t)
        }
        return { y: y, height: next }
    }

    function rowHeight(t) { return t.urgency > 0 ? 72 : 52 }
    function stateColor(t) {
        const theme = Cerdr.theme
        switch (t.state) {
        case "blocked": return theme.waiting
        case "error": return theme.error
        case "done": return theme.done
        case "working": return theme.working
        }
        return t.notified ? theme.waiting : "transparent"
    }
    function stateText(t) {
        if (t.ended) return qsTr("已结束")
        switch (t.state) {
        case "blocked":
            return ({ permission: qsTr("等你许可"), question: qsTr("等你回答"), auth: qsTr("等你登录") })[t.waitingFor]
                   || qsTr("等你处理")
        case "working": return t.progress >= 0 ? qsTr("工作中 %1%").arg(t.progress) : qsTr("工作中")
        case "done": return qsTr("已完成")
        case "error": return qsTr("出错")
        case "idle": return qsTr("空闲")
        }
        return t.notified ? qsTr("有通知") : ""
    }
    function elapsed(t) {
        const minutes = Math.floor((now - t.since) / 60000)
        if (minutes < 1 || (t.urgency === 0 && t.state !== "working")) return ""
        return " " + (minutes < 60 ? qsTr("%1 分钟").arg(minutes) : qsTr("%1 小时").arg(Math.floor(minutes / 60)))
    }

    color: Cerdr.theme.sidebar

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
            model: Cerdr.terminals
            Rectangle {
                id: row
                required property Terminal terminal
                readonly property bool current: Cerdr.terminals.current === terminal
                readonly property bool waiting: terminal.urgency > 0
                objectName: "row-" + terminal.address
                width: root.width
                height: root.rowHeight(terminal)
                y: root.places.y[terminal.address] || 0
                color: current ? Cerdr.theme.selected : mouse.hovered ? Cerdr.theme.hover : "transparent"
                Behavior on y { NumberAnimation { duration: 120 } }

                HoverHandler { id: mouse }
                TapHandler {
                    onTapped: Cerdr.terminals.select(row.terminal)
                    onDoubleTapped: root.editing = row.terminal
                }

                Rectangle {
                    x: 12; y: 14
                    width: 9; height: 9; radius: 4.5
                    color: root.stateColor(row.terminal)
                    border { width: color.a > 0 ? 0 : 1; color: Cerdr.theme.textDim }
                }
                Text {
                    id: title
                    visible: !edit.visible
                    anchors { left: parent.left; leftMargin: 30; right: status.left; rightMargin: 8 }
                    y: 6
                    height: 22
                    verticalAlignment: Text.AlignVCenter
                    font.pixelSize: Cerdr.theme.fontSize
                    text: row.terminal.label
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: row.waiting || row.current ? Cerdr.theme.textStrong : Cerdr.theme.text
                    font.bold: row.waiting
                }
                TextInput {
                    id: edit
                    visible: root.editing === row.terminal
                    anchors { left: title.left; right: parent.right; rightMargin: 12; baseline: title.baseline }
                    color: Cerdr.theme.textStrong
                    font.pixelSize: Cerdr.theme.fontSize
                    clip: true
                    onVisibleChanged: if (visible) {
                        text = row.terminal.name
                        forceActiveFocus()
                        selectAll()
                    }
                    onActiveFocusChanged: if (!activeFocus && visible) root.editing = null
                    Keys.onEscapePressed: root.editing = null
                    onAccepted: {
                        Cerdr.terminals.rename(row.terminal, text)
                        root.editing = null
                    }
                }
                Text {
                    id: status
                    visible: !edit.visible
                    anchors { right: parent.right; rightMargin: 12; baseline: title.baseline }
                    text: mouse.hovered ? "✕" : root.stateText(row.terminal) + root.elapsed(row.terminal)
                    color: row.waiting && !mouse.hovered ? root.stateColor(row.terminal) : Cerdr.theme.textDim
                    font.pixelSize: Cerdr.theme.smallFontSize
                    TapHandler {
                        margin: 8
                        gesturePolicy: TapHandler.ReleaseWithinBounds
                        onTapped: root.closeRequested(row.terminal)
                    }
                }
                Text {
                    anchors { left: title.left; right: parent.right; rightMargin: 12 }
                    y: 28
                    height: 18
                    text: [row.terminal.cwd.split("/").pop() || "/", row.terminal.branch].filter(s => s).join("  ·  ")
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Cerdr.theme.textDim
                    font.pixelSize: Cerdr.theme.smallFontSize
                }
                Text {
                    visible: row.waiting
                    anchors { left: title.left; right: parent.right; rightMargin: 12 }
                    y: 47
                    height: 18
                    text: row.terminal.message
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Cerdr.theme.textNote
                    font.pixelSize: Cerdr.theme.smallFontSize
                }
            }
        }
    }

    Column {
        id: footer
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        Rectangle { width: parent.width; height: 1; color: Cerdr.theme.border }
        Repeater {
            model: [
                { text: qsTr("跳到等待处理的"), keys: "Ctrl+Shift+J", on: Cerdr.terminals.waiting.some(t => t !== Cerdr.terminals.current),
                  run: () => Cerdr.terminals.selectWaiting() },
                { text: qsTr("新建"), keys: "Ctrl+Shift+N", on: true, run: () => root.createRequested() }
            ]
            Rectangle {
                id: button
                required property var modelData
                width: root.width
                height: 32
                color: area.hovered && modelData.on ? Cerdr.theme.hover : "transparent"
                opacity: modelData.on ? 1 : 0.4
                HoverHandler { id: area }
                TapHandler { onTapped: if (button.modelData.on) button.modelData.run() }
                Text {
                    anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
                    text: button.modelData.text
                    color: Cerdr.theme.text
                    font.pixelSize: Cerdr.theme.fontSize
                }
                Text {
                    anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    text: button.modelData.keys
                    color: Cerdr.theme.textDim
                    font.pixelSize: Cerdr.theme.smallFontSize
                }
            }
        }
    }
}
