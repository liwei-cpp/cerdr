import QtQuick
import Cerdr

// 工作区列表，按项目分组，位置不随状态变化。圆点表示其中最需要处理的面板的状态。
// 没有另外的 agent 列表时（输入 agents），在每个工作区下面列出其中的 agent。
Panel {
    id: root
    background: Cerdr.theme.sidebar

    readonly property bool listing: input.agents !== false

    // 每一项的位置和各组的标题。order 中同一项目的已经排在一起
    readonly property var places: {
        const y = {}, from = {}, headers = [], heights = {}
        for (let i = 0; i < rows.count; ++i) {
            const row = rows.itemAt(i)
            if (row) heights[row.workspace.id] = row.height
        }
        let next = 0, last = null, above = 0
        for (const w of Cerdr.workspaces.order) {
            const group = w.machine + w.project
            if (group !== last) {
                headers.push({ y: next, text: w.projectLabel, folder: canBranch(w) ? w.project : "", picture: pictureOf(w.project) })
                next += headerHeight
                above = next
            }
            last = group
            y[w.id] = next
            from[w.id] = above - next
            above = next + middle
            next += (heights[w.id] ?? 0) + (rowLook.spacing ?? 0)
        }
        return { y: y, from: from, headers: headers, height: next }  // from：连接线从哪里开始，相对于这一项
    }
    Look { id: rowLook; part: "row" }
    Look { id: groupLook; part: "group" }
    Look { id: agentLook; part: "agent" }
    Look { id: lineLook; part: "line" }
    readonly property real unit: (Cerdr.theme.fontSize + rowLook.larger) / 14  // 行高随字号变化
    readonly property int headerHeight: Math.max(Math.max(20, groupLook.height ?? 30) * unit, options.projectPictures.length > 0 ? options.projectSize + 8 : 0)
    readonly property int more: Math.max(26, rowLook.height ?? 34) - 34  // 每一项比原来高多少，内容放在中间
    readonly property real side: rowLook.padding ?? 12  // 左右的空白
    readonly property real lineX: (groupLook.padding ?? 12) + 10
    readonly property bool lined: lineLook.border !== undefined && width - lineX - side > 96  // 样式写了才画连接线，太窄时把地方让给名字
    readonly property real indent: lined ? lineX + 18 : side + 8  // 名字从哪里开始
    readonly property int middle: Math.round((17 + more / 2) * unit)  // 名字的中间
    // 有需要处理的，而且现在看不到
    readonly property bool elsewhere: Cerdr.workspaces.waiting.some(
        w => w !== Cerdr.workspaces.current || w.panels.items.some(p => p.urgency > 0 && p.hidden))

    // 按目录选，同一个项目总是同一张
    function pictureOf(project) {
        const all = options.projectPictures
        return all.length > 0 ? all[Array.from(project).reduce((n, c) => n + c.codePointAt(0), 0) % all.length] : ""
    }
    // 能不能从它的目录新建 git worktree：在本机的 git 仓库中
    function canBranch(w) { return w.machine === "local" && w.branch !== "" }
    function newWorktree(folder) {
        return { text: qsTr("新的 worktree…"), run: () => Cerdr.call("workspace.new", { folder: folder, worktree: true }) }
    }
    function manage(folder) {
        return { text: qsTr("管理 worktree…"), run: () => Cerdr.call("worktree.manage", { folder: folder }) }
    }
    function menuOf(w) {
        const items = [{ text: qsTr("改名"), run: () => root.rename(w) }, { text: qsTr("关闭"), run: () => w.close() }]
        return canBranch(w) ? [newWorktree(w.folder), manage(w.folder)].concat(items) : items
    }

    function rename(w) {
        for (let i = 0; i < rows.count; ++i)
            if (rows.itemAt(i).workspace === w) rows.itemAt(i).rename()
    }
    // 名字下面的一行：在项目中的位置，layout 需要时还有分支
    function detail(w) {
        const inside = w.folder.startsWith(w.project + "/")
        const place = inside ? w.folder.slice(w.project.length + 1) : w.folder === w.project ? "" : w.folder.split("/").pop()
        return [options.detail && place !== w.branch ? place : "", options.branch ? w.branch : ""].filter(s => s).join("  ·  ")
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
                Image {
                    id: picture
                    objectName: "projectPicture"
                    visible: source != ""
                    x: caption.visible ? caption.side : Math.round((parent.width - width) / 2)
                    anchors.verticalCenter: parent.verticalCenter
                    height: Math.min(root.options.projectSize, implicitWidth > 0 ? (parent.width - 8) * implicitHeight / implicitWidth : Infinity)
                    width: implicitHeight > 0 ? height * implicitWidth / implicitHeight : 0
                    source: group.modelData.picture
                    mipmap: true
                }
                PartText {
                    id: caption
                    readonly property real side: group.look.padding ?? 12
                    objectName: "group"
                    look: group.look
                    detail: true
                    visible: !picture.visible || width > 32  // 太窄时只有图片
                    x: side + (picture.visible ? picture.width + 10 : 0)
                    y: picture.visible ? (parent.height - height) / 2 : parent.height - height  // 没有图片时靠近下面的内容
                    width: parent.width - x - side
                    height: 20 * root.unit
                    verticalAlignment: Text.AlignVCenter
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
            id: rows
            model: Cerdr.workspaces
            Part {
                id: row
                name: "row"
                required property Workspace workspace
                readonly property bool current: Cerdr.workspaces.current === workspace
                readonly property bool waiting: workspace.urgency > 0
                readonly property string about: root.detail(workspace)
                function rename() { edit.open(workspace.name) }
                objectName: "row-" + workspace.id
                width: root.width
                height: Math.round((34 + root.more + (about ? 18 : 0)) * root.unit) + inside.height
                y: root.places.y[workspace.id] || 0
                hovered: mouse.hovered
                selected: current
                fill: current ? Cerdr.theme.selected : hovered ? Cerdr.theme.hover : "transparent"
                Behavior on y { NumberAnimation { duration: 120 } }

                HoverHandler { id: mouse }
                TapHandler {
                    onTapped: at => { if (at.position.y < inside.y) row.workspace.select() }
                    onDoubleTapped: at => { if (at.position.y < inside.y) row.rename() }
                }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: at => { if (at.position.y < inside.y) menu.open(row, at.position, root.menuOf(row.workspace)) }
                }
                StateWords { id: words; status: row.workspace.status }

                // 从标题或者上一个工作区连到这一个
                Item {
                    id: line
                    readonly property int thick: lineLook.borderWidth ?? 1
                    objectName: "line-" + row.workspace.id
                    visible: root.lined
                    x: root.lineX
                    y: root.places.from[row.workspace.id] || 0
                    width: 12
                    height: root.middle - y
                    Rectangle { width: line.thick; height: parent.height; color: lineLook.border ?? "transparent" }
                    Rectangle { x: line.thick; y: parent.height - height; width: parent.width - x; height: line.thick; color: lineLook.border ?? "transparent" }
                }
                PartText {
                    id: title
                    look: row.look
                    objectName: "name-" + row.workspace.id
                    visible: !edit.visible
                    anchors { left: parent.left; leftMargin: root.indent; right: close.left; rightMargin: 8 }
                    y: (6 + root.more / 2) * root.unit
                    height: 22 * root.unit
                    verticalAlignment: Text.AlignVCenter
                    text: row.workspace.label
                    elide: Text.ElideRight
                    ink: row.waiting || row.current ? Cerdr.theme.textStrong : Cerdr.theme.text
                    font.weight: row.waiting ? Font.DemiBold : look.boldness  // Bold 会使汉字糊成一团
                }
                NameEdit {
                    id: edit
                    over: title
                    anchors.rightMargin: root.side
                    onRenamed: name => row.workspace.rename(name)
                }
                Rectangle {
                    id: mark
                    objectName: "mark-" + row.workspace.id
                    readonly property bool bar: root.options.mark === "bar"
                    visible: bar || !close.shown
                    x: bar ? 0 : parent.width - root.side - width
                    y: bar ? 0 : Math.round(title.y + (title.height - height) / 2 + 1)
                    width: bar ? 4 : 9
                    height: bar ? row.height : 9
                    radius: bar ? 0 : 4.5
                    color: words.color
                }
                PartText {
                    id: close
                    readonly property bool shown: mouse.hovered && mouse.point.position.y < inside.y && !edit.visible
                    look: row.look
                    detail: true
                    objectName: "close-" + row.workspace.id
                    anchors { right: parent.right; rightMargin: root.side; baseline: title.baseline }
                    text: "✕"
                    opacity: shown ? 1 : 0
                    // 不能用 TapHandler：在可以滚动的列表里，它的点击会被取消
                    MouseArea {
                        visible: close.shown
                        anchors { fill: parent; margins: -8 }
                        onClicked: row.workspace.close()
                    }
                }
                PartText {
                    look: row.look
                    objectName: "place-" + row.workspace.id
                    detail: true
                    visible: text !== ""
                    anchors { left: title.left; right: parent.right; rightMargin: root.side; top: title.bottom }
                    height: 18 * root.unit
                    text: row.about
                    elide: Text.ElideRight
                }
                Column {
                    id: inside
                    width: parent.width
                    anchors.bottom: parent.bottom
                    spacing: agentLook.spacing ?? 0
                    Repeater {
                        model: root.listing ? row.workspace.agents : []
                        AgentRow {
                            id: member
                            required property Agent modelData
                            name: "agent"
                            objectName: "agent-" + modelData.panel.id
                            width: inside.width
                            agent: modelData
                            placed: false
                            pictures: root.options
                            lit: false
                            side: root.indent + 12
                            onMenuRequested: (at, items) => menu.open(member, at, items)
                        }
                    }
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
                    id: what
                    objectName: "actionName"
                    look: button.look
                    ink: Cerdr.theme.text
                    anchors { left: parent.left; leftMargin: button.look.padding ?? 12; verticalCenter: parent.verticalCenter }
                    width: Math.min(implicitWidth, parent.width - 2 * anchors.leftMargin)
                    text: button.modelData.text
                    elide: Text.ElideRight
                }
                PartText {
                    objectName: "actionKeys"
                    look: button.look
                    detail: true
                    visible: what.implicitWidth + implicitWidth + 8 <= parent.width - 2 * what.anchors.leftMargin  // 放不下时不写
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
