import QtQuick
import Cerdr

// 列出几个 worktree，由用户选择删除哪些。能不能选、默认选哪些由后台决定（Cerdr.worktrees.list 的结果）。
// 按键由使用它的一方处理
ListView {
    id: root

    property var items: []
    property bool detailed: false       // 也显示路径和“打开”
    property real maximumHeight: 1e5    // 放不下时可以滚动
    property int current: -1            // 用键盘选到的
    property var picked: []             // 选中的路径
    readonly property var chosen: items.filter(t => picked.includes(t.path))
    signal opened(var worktree)

    function toggle(index) {
        const t = items[index]
        if (t && t.removable) picked = picked.includes(t.path) ? picked.filter(p => p !== t.path) : picked.concat([t.path])
    }
    function move(step) {
        if (items.length === 0) return
        current = current < 0 ? (step > 0 ? 0 : items.length - 1) : (current + step + items.length) % items.length
        positionViewAtIndex(current, ListView.Contain)
    }
    // 正在使用 worktree 的一个程序在哪个工作区里，不在 cerdr 里时为空
    function workspaceOf(user) {
        return user.term ? Cerdr.workspaces.order.find(w => w.terminals.some(t => t.address === user.term)) || null : null
    }
    function usersOf(t) {
        const inside = [], others = []
        for (const u of t.users) {
            const workspace = workspaceOf(u), group = inside.find(g => g.workspace === workspace)
            if (!workspace) others.push(u.name)
            else if (group) group.names.push(u.name)
            else inside.push({ workspace: workspace, names: [u.name] })
        }
        const all = inside.map(g => qsTr("工作区“%1”里的 %2").arg(g.workspace.label).arg(g.names.join(qsTr("、"))))
        return (others.length > 0 ? all.concat([others.join(qsTr("、"))]) : all).join(qsTr("；"))
    }
    // 删除后会丢失的
    function loses(t) { return t.changes > 0 || t.submodules > 0 || (t.commits > 0 && t.branch === "") }
    function stateOf(t, on) {
        if (t.users.length > 0) return qsTr("正在使用：%1").arg(usersOf(t))
        if (t.locked) return qsTr("已锁住：%1").arg(t.locked)
        if (t.gone) return qsTr("目录已经不在，只剩 git 的记录")
        const parts = []
        if (t.changes > 0) parts.push((on ? qsTr("会丢失 %1 处还没有提交的改动") : qsTr("%1 处还没有提交的改动")).arg(t.changes))
        if (t.submodules > 0) parts.push((on ? qsTr("会丢失子模块里 %1 个还没有推送的提交") : qsTr("子模块里 %1 个提交还没有推送")).arg(t.submodules))
        if (t.commits > 0 && t.branch === "") parts.push((on ? qsTr("会丢失 %1 个不在分支上的提交") : qsTr("%1 个提交不在任何分支上")).arg(t.commits))
        else if (t.commits > 0) parts.push(qsTr("%1 个提交还没有合并，分支会留下").arg(t.commits))
        return parts.join(qsTr("，")) || qsTr("没有会丢失的内容")
    }
    function makerOf(t) { return t.by === "cerdr" ? qsTr("cerdr 新建") : t.by === "claude" ? qsTr("Claude 新建") : "" }

    onItemsChanged: {
        picked = items.filter(t => t.suggested).map(t => t.path)
        current = -1
    }

    implicitHeight: Math.min(maximumHeight, items.length * 46)
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    model: items
    delegate: Rectangle {
        id: row
        required property var modelData
        required property int index
        readonly property bool on: root.picked.includes(modelData.path)
        objectName: "worktree-" + modelData.path.split("/").pop()
        width: root.width
        height: 46
        radius: 4
        color: root.current === index ? Cerdr.theme.selected : mouse.containsMouse ? Cerdr.theme.hover : "transparent"

        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: root.toggle(row.index)
        }
        Rectangle {  // 勾选框
            id: box
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            width: 16
            height: 16
            radius: 3
            opacity: row.modelData.removable ? 1 : 0.35
            color: row.on ? Cerdr.theme.accent : "transparent"
            border { width: row.on ? 0 : 1; color: Cerdr.theme.textDim }
            Text {
                visible: row.on
                anchors.centerIn: parent
                text: "✓"
                color: Cerdr.theme.background
                font { pixelSize: 12; weight: Font.DemiBold }
            }
        }
        Text {
            id: name
            anchors { left: box.right; leftMargin: 10; right: maker.left; rightMargin: 10 }
            y: 5
            text: row.modelData.branch || qsTr("%1（没有分支）").arg(row.modelData.path.split("/").pop())
            textFormat: Text.PlainText
            elide: Text.ElideMiddle
            color: row.modelData.removable ? Cerdr.theme.textStrong : Cerdr.theme.textDim
            font.pixelSize: Cerdr.theme.fontSize
        }
        Text {
            id: maker
            anchors { right: open.visible ? open.left : parent.right; rightMargin: 10; baseline: name.baseline }
            text: root.makerOf(row.modelData)
            color: Cerdr.theme.textDim
            font.pixelSize: Cerdr.theme.smallFontSize
        }
        Text {
            objectName: "worktreeState"
            anchors { left: name.left; right: open.visible ? open.left : parent.right; rightMargin: 10 }
            y: 25
            text: root.stateOf(row.modelData, row.on) + (root.detailed ? "  ·  " + Cerdr.shortPath(row.modelData.path) : "")
            textFormat: Text.PlainText
            elide: row.modelData.users.length > 0 ? Text.ElideRight : Text.ElideMiddle  // 由谁使用比路径重要
            color: row.on && root.loses(row.modelData) ? Cerdr.theme.error : Cerdr.theme.textDim
            font.pixelSize: Cerdr.theme.smallFontSize
        }
        TextButton {
            id: open
            objectName: "openWorktree"
            visible: root.detailed && !row.modelData.gone && (mouse.containsMouse || hovered || root.current === row.index)
            anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
            text: qsTr("打开")
            onClicked: root.opened(row.modelData)
        }
    }
}
