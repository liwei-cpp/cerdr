import QtQuick
import Cerdr

// 工作区列表，按项目分组，位置不随状态变化。圆点表示其中最需要处理的面板的状态。
// 没有另外的 agent 列表时（输入 agents），在每个工作区下面列出其中的 agent。
// 所在的一列可以收起，这时很窄，只有编号、圆点和 layout 写的图片。
Panel {
    id: root
    background: Cerdr.theme.sidebar

    readonly property bool narrow: width > 0 && width < 64
    readonly property bool listing: input.agents !== false && (!narrow || options.resting.length > 0)  // 只有编号时不重复列出
    readonly property bool rightward: Cerdr.layout.foldSide === "right"  // 列表在窗口的右边
    onNarrowChanged: aside.close()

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
                const height = !narrow || options.projectPictures.length > 0 ? headerHeight : last === null ? 0 : 9  // 很窄时是一条线
                headers.push({ y: next, height: height, text: w.projectLabel, folder: canBranch(w) ? w.project : "", picture: pictureOf(w.project) })
                next += height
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
    readonly property bool branched: options.branchIcon && width - lineX - side > 96  // 名字前面有分支的图标
    readonly property real iconX: lined ? lineX + 17 : lineX + 14
    readonly property real indent: branched ? iconX + 20 : lined ? lineX + 18 : side + 8  // 名字从哪里开始
    readonly property int rowSize: narrow ? 30 : 34 + more  // 每一项的高度，不包括下面的 agent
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
    // 写在名字右边：在项目中的位置，layout 需要时还有分支。没有起名的已经用分支作为名字，不重复写
    function detail(w) {
        const inside = w.folder.startsWith(w.project + "/")
        const place = inside ? w.folder.slice(w.project.length + 1) : w.folder === w.project ? "" : w.folder.split("/").pop()
        return [options.detail && place !== w.branch ? place : "", options.branch && w.name !== "" && w.name !== w.branch ? w.branch : ""].filter(s => s).join("  ·  ")
    }

    // 最上面的一行：左边是 cerdr 的图标和名字，打开设置；右边新建工作区、收起这一列。收起后从上到下排列，展开的按钮在最上面
    Part {
        id: header
        name: "header"
        objectName: "header"
        width: root.width
        height: root.narrow ? create.y + create.height + 9 : 34

        component HeaderButton: IconButton {
            id: button
            property var says
            around: header.look
            onMouseOverChanged: aside.point(button, mouseOver)
        }
        HeaderButton {
            id: fold
            objectName: "fold"
            visible: Cerdr.layout.foldSide !== ""
            x: root.width - width - 9
            y: Math.round((34 - height) / 2)
            rotation: root.rightward ? 180 : 0
            icon: "fold.svg"
            says: ({ title: Cerdr.layout.folded ? qsTr("展开") : qsTr("收起"), detail: Cerdr.shortcuts["layout.fold"] || "" })
            onClicked: {
                aside.close()  // 按钮要移到别处
                Cerdr.call("layout.fold")
            }
        }
        Part {
            id: app
            readonly property bool named: !root.narrow && x + brand.x + brand.implicitWidth + 11 <= create.x  // 放不下时只有图标
            readonly property var says: ({ title: qsTr("设置"), detail: Cerdr.shortcuts["settings.show"] || "" })
            objectName: "cerdr"
            name: "iconButton"
            hovered: appMouse.hovered
            visible: root.narrow || create.x >= 9 + 30  // “设置”在 ⋯ 菜单里也有，太窄时让给别的
            x: 9
            y: root.narrow && fold.visible ? fold.y + 32 : fold.y
            width: !named ? fold.width : brand.x + brand.implicitWidth + 7
            height: fold.height
            corner: 4
            fill: hovered ? Cerdr.theme.raised : "transparent"
            HoverHandler {
                id: appMouse
                onHoveredChanged: aside.point(app, hovered)
            }
            TapHandler { onTapped: Cerdr.call("settings.show") }
            Icon {
                x: 7
                anchors.verticalCenter: parent.verticalCenter
                width: 16
                height: 16
                source: "cerdr.svg"
                color: app.look.text ?? header.look.text ?? Cerdr.theme.accent
            }
            PartText {
                id: brand
                look: header.look
                visible: app.named
                x: 29
                anchors.verticalCenter: parent.verticalCenter
                text: "cerdr"
                font.weight: Font.DemiBold
            }
        }
        HeaderButton {
            id: create
            objectName: "create"
            x: root.narrow ? 9 : (fold.visible ? fold.x - 2 : root.width - 9) - width
            y: root.narrow ? app.y + 32 : fold.y
            icon: "new.svg"
            says: ({ title: qsTr("新建"), detail: Cerdr.shortcuts["workspace.new"] || "" })
            onClicked: Cerdr.call("workspace.new")
        }
        Rectangle {
            visible: root.narrow
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 8; bottomMargin: 3 }
            height: 1
            color: Cerdr.theme.border
        }
    }

    Flickable {
        id: scroll
        anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: footer.visible ? footer.top : parent.bottom; bottomMargin: footer.visible ? 1 : 0 }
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
                height: modelData.height
                Rectangle {  // 不同的项目之间
                    objectName: "projectLine"
                    visible: root.narrow && !picture.visible && group.height > 0
                    anchors { left: parent.left; right: parent.right; margins: 8; verticalCenter: parent.verticalCenter }
                    height: 1
                    color: Cerdr.theme.border
                }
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
                    visible: !root.narrow && (!picture.visible || width > 32)  // 太窄时只有图片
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
                readonly property string about: root.narrow ? "" : root.detail(workspace)
                readonly property var says: ({ title: workspace.label, detail: [workspace.projectLabel, root.detail(workspace)].filter(s => s && s !== workspace.label).join("  ·  "),
                                               state: [words.name, words.elapsed].filter(s => s).join(" "), color: words.color })
                function rename() {
                    if (root.narrow) aside.rename(row, workspace.name, name => row.workspace.rename(name))
                    else edit.open(workspace.name)
                }
                readonly property bool explained: root.narrow && mouse.hovered && mouse.point.position.y < inside.y
                onExplainedChanged: aside.point(row, explained)
                objectName: "row-" + workspace.id
                width: root.width
                height: Math.round(root.rowSize * root.unit) + inside.height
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
                    look: row.look
                    objectName: "number-" + row.workspace.id
                    visible: root.narrow
                    width: parent.width
                    height: Math.round(root.rowSize * root.unit)
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    text: Cerdr.workspaces.order.indexOf(row.workspace) + 1
                    ink: title.ink
                    font.weight: title.font.weight
                }
                PartText {
                    id: title
                    look: row.look
                    objectName: "name-" + row.workspace.id
                    visible: !edit.visible && !root.narrow
                    anchors { left: parent.left; leftMargin: root.indent; right: place.left; rightMargin: place.width > 0 ? 8 : 0 }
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
                    x: bar ? 0 : root.narrow ? Math.round(parent.width / 2) + 8 : parent.width - root.side - width
                    y: bar ? 0 : root.narrow ? Math.round((root.rowSize / 2 - 9) * root.unit) : Math.round(title.y + (title.height - height) / 2 + 1)
                    width: bar ? 4 : root.narrow ? 8 : 9
                    height: bar ? row.height : width
                    radius: bar ? 0 : 4.5
                    color: words.color
                }
                PartText {
                    id: close
                    readonly property bool shown: !root.narrow && mouse.hovered && mouse.point.position.y < inside.y && !edit.visible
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
                    id: place
                    // 右边给圆点和 ✕ 留出位置。先给名字留一些，剩下的太窄时不写
                    readonly property real end: parent.width - root.side - 17
                    readonly property real free: end - root.indent - 8 - Math.min(title.implicitWidth, (end - root.indent) * 0.6)
                    look: row.look
                    objectName: "place-" + row.workspace.id
                    detail: true
                    visible: !edit.visible && !root.narrow && width > 0
                    x: end - width
                    anchors.baseline: title.baseline
                    width: implicitWidth <= free ? implicitWidth : free >= 40 ? free : 0
                    text: row.about
                    elide: Text.ElideRight
                }
                Icon {
                    objectName: "branch-" + row.workspace.id
                    visible: root.branched && row.workspace.branch !== ""
                    x: root.iconX
                    y: Math.round(title.y + (title.height - height) / 2)
                    width: 14
                    height: 14
                    source: "branch.svg"
                    color: row.look.detail ?? Cerdr.theme.textDim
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
                            note: aside
                            lit: false
                            side: root.indent + 12
                            onMenuRequested: (at, items) => menu.open(member, at, items)
                        }
                    }
                }
            }
        }
    }

    // 有 agent 列表时，等你处理的已经在那里的最上面
    Part {
        id: footer
        name: "action"
        objectName: "nextWaiting"
        visible: !root.narrow && root.input.agents !== false
        hovered: area.hovered && root.elsewhere
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: Math.max(24, look.height ?? 32) * root.unit
        fill: hovered ? Cerdr.theme.hover : "transparent"
        Rectangle { y: -1; width: parent.width; height: 1; color: Cerdr.theme.border }
        HoverHandler { id: area }
        TapHandler { onTapped: if (root.elsewhere) Cerdr.workspaces.selectWaiting() }
        PartText {
            id: what
            objectName: "actionName"
            look: footer.look
            ink: Cerdr.theme.text
            opacity: root.elsewhere ? 1 : 0.4
            anchors { left: parent.left; leftMargin: footer.look.padding ?? 12; verticalCenter: parent.verticalCenter }
            width: Math.min(implicitWidth, parent.width - 2 * anchors.leftMargin)
            text: qsTr("跳到等待处理的")
            elide: Text.ElideRight
        }
        PartText {
            objectName: "actionKeys"
            look: footer.look
            detail: true
            opacity: what.opacity
            visible: what.implicitWidth + implicitWidth + 8 <= parent.width - 2 * what.anchors.leftMargin  // 放不下时不写
            anchors { right: parent.right; rightMargin: footer.look.padding ?? 12; verticalCenter: parent.verticalCenter }
            text: Cerdr.shortcuts["workspace.waiting"] || ""
        }
    }

    ScrollMark { area: scroll }
    SideNote {
        id: aside
        below: !root.narrow  // 展开时只用于最上面一行的按钮
    }
    PopupMenu {
        id: menu
        objectName: "workspaceMenu"
        anchors.fill: parent
        onVisibleChanged: if (visible) aside.close()
    }
}
