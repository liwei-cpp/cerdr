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
            next += rowHeight(w) + (rowLook.spacing ?? 0)
        }
        return { y: y, headers: headers, height: next }
    }
    Look { id: rowLook; part: "row" }
    Look { id: groupLook; part: "group" }
    readonly property real unit: (Cerdr.theme.fontSize + rowLook.larger) / 14  // 行高随字号变化
    readonly property int headerHeight: Math.max(20, groupLook.height ?? 30) * unit
    readonly property int more: Math.max(26, rowLook.height ?? 34) - 34  // 每一项比原来高多少，内容放在中间
    readonly property real side: rowLook.padding ?? 12  // 左右的空白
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
            Part {
                id: group
                required property var modelData
                name: "group"
                y: modelData.y
                width: root.width
                height: root.headerHeight
                PartText {
                    objectName: "group"
                    look: group.look
                    detail: true
                    meaning: group.modelData.waiting ? Cerdr.theme.waiting : undefined
                    x: group.look.padding ?? 12
                    y: parent.height - height - 4  // 靠近下面的内容
                    width: parent.width - 2 * x
                    text: group.modelData.text
                    elide: Text.ElideRight
                }
                TapHandler {
                    enabled: group.modelData.folder !== ""
                    acceptedButtons: Qt.RightButton
                    onTapped: at => menu.open(group, at.position, [root.newWorktree(group.modelData.folder), root.manage(group.modelData.folder)])
                }
            }
        }
        Repeater {
            model: Cerdr.workspaces
            Part {
                id: row
                name: "row"
                required property Workspace workspace
                readonly property bool current: Cerdr.workspaces.current === workspace
                readonly property bool waiting: workspace.urgency > 0
                objectName: "row-" + workspace.id
                width: root.width
                height: root.rowHeight(workspace)
                y: root.places.y[workspace.id] || 0
                hovered: mouse.hovered
                selected: current
                fill: current ? Cerdr.theme.selected : hovered ? Cerdr.theme.hover : "transparent"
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
                    x: bar ? 0 : root.side
                    y: bar ? 0 : Math.round(title.y + (title.height - height) / 2 + 1)
                    width: bar ? 4 : 9
                    height: bar ? row.height : 9
                    radius: bar ? 0 : 4.5
                    color: root.stateColor(row.workspace.status)
                    border { width: bar || color.a > 0 ? 0 : 1; color: row.look.detail ?? Cerdr.theme.textDim }
                }
                PartText {
                    id: title
                    look: row.look
                    visible: !edit.visible
                    anchors { left: parent.left; leftMargin: root.side + (root.options.mark === "bar" ? 2 : 18); right: status.left; rightMargin: 8 }
                    y: (6 + root.more / 2) * root.unit
                    height: 22 * root.unit
                    verticalAlignment: Text.AlignVCenter
                    text: row.workspace.label
                    elide: Text.ElideRight
                    ink: row.waiting || row.current ? Cerdr.theme.textStrong : Cerdr.theme.text
                    font.weight: row.waiting ? Font.DemiBold : look.boldness  // Bold 会使汉字糊成一团
                }
                TextInput {
                    id: edit
                    visible: root.editing === row.workspace
                    anchors { left: title.left; right: parent.right; rightMargin: root.side; baseline: title.baseline }
                    color: title.color
                    font: title.font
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
                PartText {
                    id: status
                    look: row.look
                    detail: true
                    meaning: row.waiting && !mouse.hovered ? root.stateColor(row.workspace.status) : undefined
                    objectName: "status-" + row.workspace.id
                    visible: !edit.visible
                    anchors { right: parent.right; rightMargin: root.side; baseline: title.baseline }
                    text: mouse.hovered ? "✕" : root.stateText(row.workspace.status) + root.elapsed(row.workspace.status)
                    // 不能用 TapHandler：在可以滚动的列表里，它的点击会被取消
                    MouseArea {
                        anchors { fill: parent; margins: -8 }
                        onClicked: row.workspace.close()
                    }
                }
                PartText {
                    id: about
                    look: row.look
                    detail: true
                    visible: text !== ""
                    anchors { left: title.left; right: parent.right; rightMargin: root.side; top: title.bottom }
                    height: 18 * root.unit
                    text: root.detail(row.workspace)
                    elide: Text.ElideRight
                }
                PartText {
                    look: row.look
                    detail: true
                    ink: Cerdr.theme.textNote
                    visible: row.waiting
                    anchors { left: title.left; right: parent.right; rightMargin: root.side; top: about.visible ? about.bottom : title.bottom; topMargin: 1 }
                    height: 18 * root.unit
                    text: row.workspace.status.text
                    elide: Text.ElideRight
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
            Part {
                id: button
                required property var modelData
                name: "action"
                hovered: area.hovered && modelData.on
                width: root.width
                height: Math.max(24, look.height ?? 32) * root.unit
                fill: hovered ? Cerdr.theme.hover : "transparent"
                opacity: modelData.on ? 1 : 0.4
                HoverHandler { id: area }
                TapHandler { onTapped: if (button.modelData.on) button.modelData.run() }
                PartText {
                    look: button.look
                    ink: Cerdr.theme.text
                    anchors { left: parent.left; leftMargin: button.look.padding ?? 12; verticalCenter: parent.verticalCenter }
                    text: button.modelData.text
                }
                PartText {
                    look: button.look
                    detail: true
                    anchors { right: parent.right; rightMargin: button.look.padding ?? 12; verticalCenter: parent.verticalCenter }
                    text: button.modelData.keys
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
