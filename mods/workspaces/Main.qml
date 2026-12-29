import QtQuick
import Cerdr

// 工作区列表。需要处理的单独排在最上面，其余的按项目分组，每一项显示其中 agent 的状态。
Panel {
    id: root
    background: Cerdr.theme.sidebar

    property Workspace editing: null  // 正在改名的工作区
    property real now: Date.now()

    // 每一项的位置和各组的标题。order 中同一项目的已经排在一起
    readonly property var places: {
        const y = {}, headers = [], order = Cerdr.workspaces.order
        const projects = Array.from(new Set(order.map(w => w.project)))
        let next = 0, last = null
        for (const w of order) {
            const group = w.urgency > 0 ? "" : w.machine + w.project
            if (group !== last)
                headers.push({ y: next, waiting: group === "", text: group === "" ? qsTr("等你处理") : projectName(w.project, projects),
                               folder: group !== "" && canBranch(w) ? w.project : "" })
            if (group !== last) next += headerHeight
            last = group
            y[w.id] = next
            next += rowHeight(w)
        }
        return { y: y, headers: headers, height: next }
    }
    readonly property real unit: Cerdr.theme.fontSize / 14  // 行高随字号变化
    readonly property int headerHeight: 30 * unit
    readonly property int more: options.rowHeight - 34  // 每一项比原来高多少，内容放在中间
    // 有需要处理的，而且现在看不到
    readonly property bool elsewhere: Cerdr.workspaces.waiting.some(
        w => w !== Cerdr.workspaces.current || w.panels.items.some(p => p.urgency > 0 && p.hidden))

    // 能不能从它的目录新建 git worktree：在本机的 git 仓库中
    function canBranch(w) { return w.machine === "local" && w.branch !== "" }
    function newWorktree(folder) {
        return { text: qsTr("新的 worktree…"), run: () => Cerdr.call("workspace.new", { folder: folder, worktree: true }) }
    }
    function manage(folder) {
        return { text: qsTr("管理 worktree…"), run: () => Cerdr.call("worktree.manage", { folder: folder }) }
    }
    function menuOf(w) {
        const items = [{ text: qsTr("改名"), run: () => root.editing = w }, { text: qsTr("关闭"), run: () => w.close() }]
        return canBranch(w) ? [newWorktree(w.folder), manage(w.folder)].concat(items) : items
    }

    function rowHeight(w) { return Math.round((34 + more + (detail(w) ? 18 : 0) + (w.urgency > 0 ? 20 : 0)) * unit) }
    // 项目的目录名。有同名的项目时加上所在的目录，以便区分
    function projectName(path, all) {
        const short = Cerdr.shortPath(path), parts = short.split("/"), name = parts.pop() || "/"
        const same = all.some(p => p !== path && p.split("/").pop() === path.split("/").pop())
        return same && parts.length > 0 ? (parts.pop() || "") + "/" + name : name
    }
    // 名字下面的一行：在项目中的位置和分支
    function detail(w) {
        if (!options.detail) return ""
        const inside = w.folder.startsWith(w.project + "/")
        const place = inside ? w.folder.slice(w.project.length + 1) : w.folder === w.project ? "" : w.folder.split("/").pop()
        const project = w.urgency > 0 ? projectName(w.project, []) : ""
        return [project, place, w.branch].filter(s => s).join("  ·  ")
    }
    // 以下的 s 是工作区的状态
    function stateColor(s) {
        const theme = Cerdr.theme
        switch (s.state) {
        case "error":
        case "unusable": return theme.error
        case "done": return theme.done
        case "working": return theme.working
        }
        return s.urgency > 0 ? theme.waiting : "transparent"
    }
    function stateText(s) {
        switch (s.state) {
        case "blocked":
            return ({ permission: qsTr("等你许可"), question: qsTr("等你回答"), auth: qsTr("等你登录") })[s.kind] || qsTr("等你处理")
        case "working": return s.progress >= 0 ? qsTr("工作中 %1%").arg(s.progress) : qsTr("工作中")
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
    function elapsed(s) {
        const minutes = Math.floor((now - s.since) / 60000)
        if (minutes < 1 || (s.urgency === 0 && s.state !== "working")) return ""
        return " " + (minutes < 60 ? qsTr("%1 分钟").arg(minutes) : qsTr("%1 小时").arg(Math.floor(minutes / 60)))
    }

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
            model: root.places.headers
            Text {
                required property var modelData
                objectName: "group"
                x: 12
                y: modelData.y + root.headerHeight - height - 4  // 靠近下面的内容
                width: root.width - 24
                text: modelData.text
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: modelData.waiting ? Cerdr.theme.waiting : Cerdr.theme.textDim
                font.pixelSize: Cerdr.theme.smallFontSize
                TapHandler {
                    enabled: modelData.folder !== ""
                    acceptedButtons: Qt.RightButton
                    onTapped: at => menu.open(parent, at.position, [root.newWorktree(parent.modelData.folder), root.manage(parent.modelData.folder)])
                }
            }
        }
        Repeater {
            model: Cerdr.workspaces
            Rectangle {
                id: row
                required property Workspace workspace
                readonly property bool current: Cerdr.workspaces.current === workspace
                readonly property bool waiting: workspace.urgency > 0
                objectName: "row-" + workspace.id
                width: root.width
                height: root.rowHeight(workspace)
                y: root.places.y[workspace.id] || 0
                color: current ? Cerdr.theme.selected : mouse.hovered ? Cerdr.theme.hover : "transparent"
                Behavior on y { NumberAnimation { duration: 120 } }

                HoverHandler { id: mouse }
                TapHandler {
                    onTapped: row.workspace.select()
                    onDoubleTapped: root.editing = row.workspace
                }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: at => menu.open(row, at.position, root.menuOf(row.workspace))
                }

                Rectangle {
                    objectName: "mark"
                    readonly property bool bar: root.options.mark === "bar"
                    x: bar ? 0 : 12
                    y: bar ? 0 : Math.round(title.y + (title.height - height) / 2 + 1)
                    width: bar ? 4 : 9
                    height: bar ? row.height : 9
                    radius: bar ? 0 : 4.5
                    color: root.stateColor(row.workspace.status)
                    border { width: bar || color.a > 0 ? 0 : 1; color: Cerdr.theme.textDim }
                }
                Text {
                    id: title
                    visible: !edit.visible
                    anchors { left: parent.left; leftMargin: root.options.mark === "bar" ? 14 : 30; right: status.left; rightMargin: 8 }
                    y: (6 + root.more / 2) * root.unit
                    height: 22 * root.unit
                    verticalAlignment: Text.AlignVCenter
                    font.pixelSize: Cerdr.theme.fontSize
                    text: row.workspace.label
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: row.waiting || row.current ? Cerdr.theme.textStrong : Cerdr.theme.text
                    font.weight: row.waiting ? Font.DemiBold : Font.Normal  // Bold 会使汉字糊成一团
                }
                TextInput {
                    id: edit
                    visible: root.editing === row.workspace
                    anchors { left: title.left; right: parent.right; rightMargin: 12; baseline: title.baseline }
                    color: Cerdr.theme.textStrong
                    font.pixelSize: Cerdr.theme.fontSize
                    clip: true
                    onVisibleChanged: if (visible) {
                        text = row.workspace.name
                        forceActiveFocus()
                        selectAll()
                    }
                    onActiveFocusChanged: if (!activeFocus && visible) root.editing = null
                    Keys.onEscapePressed: root.editing = null
                    onAccepted: {
                        row.workspace.rename(text)
                        root.editing = null
                    }
                }
                Text {
                    id: status
                    objectName: "status-" + row.workspace.id
                    visible: !edit.visible
                    anchors { right: parent.right; rightMargin: 12; baseline: title.baseline }
                    text: mouse.hovered ? "✕" : root.stateText(row.workspace.status) + root.elapsed(row.workspace.status)
                    color: !row.waiting || mouse.hovered ? Cerdr.theme.textDim : root.stateColor(row.workspace.status)
                    font.pixelSize: Cerdr.theme.smallFontSize
                    // 不能用 TapHandler：在可以滚动的列表里，它的点击会被取消
                    MouseArea {
                        anchors { fill: parent; margins: -8 }
                        onClicked: row.workspace.close()
                    }
                }
                Text {
                    id: about
                    visible: text !== ""
                    anchors { left: title.left; right: parent.right; rightMargin: 12; top: title.bottom }
                    height: 18 * root.unit
                    text: root.detail(row.workspace)
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Cerdr.theme.textDim
                    font.pixelSize: Cerdr.theme.smallFontSize
                }
                Text {
                    visible: row.waiting
                    anchors { left: title.left; right: parent.right; rightMargin: 12; top: about.visible ? about.bottom : title.bottom; topMargin: 1 }
                    height: 18 * root.unit
                    text: row.workspace.status.text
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
                { text: qsTr("跳到等待处理的"), keys: Cerdr.shortcuts["workspace.waiting"] || "", on: root.elsewhere,
                  run: () => Cerdr.workspaces.selectWaiting() },
                { text: qsTr("新建"), keys: Cerdr.shortcuts["workspace.new"] || "", on: true, run: () => Cerdr.call("workspace.new") }
            ]
            Rectangle {
                id: button
                required property var modelData
                width: root.width
                height: 32 * root.unit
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

    PopupMenu {
        id: menu
        objectName: "workspaceMenu"
        anchors.fill: parent
    }
}
