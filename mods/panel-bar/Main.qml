import QtQuick
import Cerdr

// 面板的标题栏：标题或标签页，复制打开的文件的路径，换用能做同一件事的另一个 mod，固定使用，放大，关闭。
Panel {
    id: root
    objectName: "panelBar"
    background: bar.look.fill === undefined ? Cerdr.theme.sidebar : "transparent"
    implicitHeight: Math.max(24, bar.look.height ?? 28)

    readonly property var job: target ? Cerdr.functions[target.function] || null : null
    // 按安装顺序排列，切换之后各项的位置不变
    readonly property var choices: job ? Cerdr.mods.filter(m => job.providers.includes(m.id)) : []
    readonly property string modTitle: {
        const m = choices.find(m => m.id === root.target.mod)
        return m ? m.title : ""
    }
    readonly property bool pinned: job !== null && job.pinned === target.mod
    readonly property var pages: target ? target.tabs : []
    // 有几个做同一件事的面板，要靠标题区分
    readonly property bool several: target !== null && workspace !== null && workspace.panels.items.filter(
        p => target.function ? p.function === target.function : p.mod === target.mod).length > 1
    readonly property real room: right.x - pin.width - 24 - (path.visible ? path.width + 4 : 0)  // 左边可以使用的宽度
    // 标题或标签页到哪里为止，都没有时为 0；taken 再加上后面的两个按钮
    readonly property real named: tabs.visible ? tabs.x + tabs.width : name.visible ? name.x + name.width : 0
    readonly property real taken: path.visible ? path.x + path.width : named
    readonly property real iconSize: Math.max(14, height - 10)
    property var pointed: null  // 鼠标所在的按钮

    // 拖动标题栏时，按住的是哪一个面板
    function panelAt(x, y) {
        const i = tabs.visible ? tabs.indexAt(x - tabs.x + tabs.contentX, y) : -1
        return i >= 0 ? pages[i] : target
    }

    component Button: IconButton {
        id: button
        property string hint
        width: 26
        height: 22
        iconSize: 14
        around: bar.look
        onMouseOverChanged: if (mouseOver) root.pointed = button
                            else if (root.pointed === button) root.pointed = null
        Component.onDestruction: if (root.pointed === button) root.pointed = null
    }

    Part {
        id: bar
        name: "bar"
        selected: root.target !== null && root.target.active
        mark: ""
        anchors.fill: parent
    }
    Rectangle {
        visible: bar.look.border === undefined && bar.look.image === undefined
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Cerdr.theme.border
    }

    // 左边依次是：图标，标题或标签页，能做同一件事的 mod
    Icon {
        id: icon
        objectName: "barIcon"
        readonly property real taken: visible ? width + 8 : 0
        visible: root.pages.length === 0 && root.target !== null && root.target.icon.toString() !== ""
        source: root.target ? root.target.icon : ""
        x: name.visible ? name.x - taken : 8
        anchors.verticalCenter: parent.verticalCenter
        width: root.iconSize; height: root.iconSize
        color: bar.look.text ?? Cerdr.theme.icon
    }
    PartText {
        id: name
        objectName: "barTitle"
        look: bar.look
        detail: root.several && !root.target.active
        size: Cerdr.theme.smallFontSize
        ink: !root.several ? Cerdr.theme.text : root.target.active ? Cerdr.theme.textStrong : Cerdr.theme.textDim
        visible: root.pages.length === 0 && (root.choices.length < 2 || root.several)
        readonly property real start: icon.visible ? 8 + icon.taken : 12
        x: root.options.centered && !mods.visible ? Math.max(start, Math.min(Math.round((root.width - width) / 2), root.room - width)) : start
        width: Math.min(implicitWidth, root.room - mods.width - icon.taken)
        anchors.verticalCenter: parent.verticalCenter
        text: root.target ? root.target.title : ""
        elide: Text.ElideRight
    }
    ListView {
        id: tabs
        visible: root.pages.length > 0
        anchors { left: parent.left; leftMargin: 6; top: parent.top; bottom: parent.bottom }
        width: visible ? Math.min(contentWidth, root.room - mods.width) : 0
        orientation: ListView.Horizontal
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        spacing: 2
        model: root.pages
        currentIndex: root.pages.indexOf(root.target)  // 太多时滚动到它
        highlightMoveDuration: 0
        interactive: contentWidth > width  // 放得下时，拖动是移动面板，不是滚动
        delegate: Item {
            id: tab
            required property PanelInfo modelData
            readonly property bool current: modelData === root.target
            objectName: "tab-" + modelData.id
            width: Math.min(220 + face.taken, title.x + title.implicitWidth + 26)
            height: tabs.height
            Part {
                id: page
                name: "tab"
                hovered: pagePointer.hovered
                selected: tab.current
                anchors { fill: parent; topMargin: 3; bottomMargin: 3 }
                corner: 4
                fill: selected ? Cerdr.theme.accentBackground : hovered ? Cerdr.theme.raised : "transparent"
            }
            HoverHandler { id: pagePointer }
            TapHandler { onTapped: tab.modelData.show() }
            Icon {
                id: face
                objectName: "tabIcon"
                readonly property real taken: visible ? width + 6 : 0
                visible: tab.modelData.icon.toString() !== ""
                source: tab.modelData.icon
                x: 6
                anchors.verticalCenter: parent.verticalCenter
                width: root.iconSize; height: root.iconSize
                color: page.look.text ?? bar.look.text ?? Cerdr.theme.icon
            }
            Rectangle {  // 需要用户处理
                objectName: "tabMark"
                visible: tab.modelData.urgency > 0
                x: 8 + face.taken
                anchors.verticalCenter: parent.verticalCenter
                width: 7; height: 7; radius: 3.5
                color: {
                    const state = tab.modelData.status.state
                    return state === "done" ? Cerdr.theme.done : state === "error" ? Cerdr.theme.error : Cerdr.theme.waiting
                }
            }
            PartText {
                id: title
                objectName: "tabTitle"
                look: page.look
                size: Cerdr.theme.smallFontSize
                ink: tab.current ? Cerdr.theme.textStrong : bar.look.text ?? Cerdr.theme.text
                x: (tab.modelData.urgency > 0 ? 21 : 8) + face.taken
                width: Math.min(implicitWidth, parent.width - x - 26)
                anchors.verticalCenter: parent.verticalCenter
                text: tab.modelData.title
                elide: Text.ElideRight
            }
            Item {
                objectName: "closeTab-" + tab.modelData.id
                anchors { right: parent.right; rightMargin: 3; verticalCenter: parent.verticalCenter }
                width: 20
                height: 20
                Rectangle {
                    anchors { fill: parent; margins: 2 }
                    radius: 3
                    color: Cerdr.theme.selected
                    visible: over.containsMouse
                }
                Icon {
                    anchors.centerIn: parent
                    width: 12; height: 12
                    source: "close.svg"
                    color: page.look.text ?? bar.look.text ?? Cerdr.theme.icon
                }
                MouseArea {  // 不能用 TapHandler：在可以滚动的列表里，它的点击会被取消
                    id: over
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: tab.modelData.close()
                }
            }
        }
    }
    Row {  // 里面打开的是一个文件
        id: path
        visible: root.target !== null && root.target.file !== ""
        x: root.named > 0 ? root.named + 4 : 6 + icon.taken
        anchors.verticalCenter: parent.verticalCenter
        Button {
            id: copy
            objectName: "copyFile"
            icon: copied.running ? "copied.svg" : "copy.svg"
            hint: copied.running ? qsTr("已经复制") : qsTr("复制完整路径")
            onClicked: {
                root.target.copyFile()
                copied.restart()
            }
            Timer { id: copied; interval: 1500 }
        }
        Button {
            objectName: "showFile"
            icon: "folder.svg"
            hint: qsTr("打开所在位置")
            onClicked: root.target.showFile()
        }
    }
    ListView {
        id: mods
        visible: root.choices.length > 1
        anchors { top: parent.top; bottom: parent.bottom }
        x: root.taken > 0 ? root.taken + 10 : 6 + icon.taken
        // 与标题或标签页一起显示时，最多占一半
        width: visible ? Math.min(contentWidth, tabs.visible || name.visible ? root.room / 2 : root.room) : 0
        orientation: ListView.Horizontal
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        interactive: contentWidth > width
        spacing: 2
        model: root.choices
        delegate: Item {
            id: choice
            required property var modelData
            readonly property bool current: modelData.id === root.target.mod
            objectName: "use-" + modelData.id
            width: label.implicitWidth + 16
            height: mods.height
            Part {
                id: box
                name: "tab"
                hovered: pointer.hovered
                selected: choice.current
                anchors { fill: parent; topMargin: 3; bottomMargin: 3 }
                corner: 4
                fill: selected ? Cerdr.theme.accentBackground : hovered ? Cerdr.theme.raised : "transparent"
            }
            HoverHandler { id: pointer }
            TapHandler { onTapped: if (!choice.current) root.target.use(choice.modelData.id) }
            PartText {
                id: label
                look: box.look
                size: Cerdr.theme.smallFontSize
                ink: choice.current ? Cerdr.theme.textStrong : bar.look.text ?? Cerdr.theme.text
                anchors.centerIn: parent
                text: choice.modelData.title
            }
        }
    }

    // 说的是用哪个 mod，因此跟在 mod 的名称后面；右边的几个按钮对所有面板都一样
    Button {
        id: pin
        objectName: "pin"
        visible: root.choices.length > 1 || (root.job !== null && root.job.pinned !== "")  // 固定的那个可能已经卸载
        x: (mods.visible ? mods.x + mods.width : root.taken) + 2
        anchors.verticalCenter: parent.verticalCenter
        icon: root.pinned ? "pinned.svg" : "pin.svg"
        tint: root.pinned ? Cerdr.theme.waiting : undefined
        hint: root.pinned ? qsTr("总是使用“%1”，点击取消").arg(root.modTitle) : qsTr("以后总是使用“%1”").arg(root.modTitle)
        onClicked: Cerdr.pin(root.target.function, root.pinned ? "" : root.target.mod)
    }
    PartText {
        id: hint
        objectName: "barHint"
        look: bar.look
        detail: true
        visible: text !== "" && x > pin.x + pin.width
        anchors { right: right.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
        text: root.pointed ? root.pointed.hint : ""
    }
    Row {
        id: right
        anchors { right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter }
        Button {
            objectName: "maximize"
            visible: root.workspace !== null && root.workspace.panels.count > 1
            icon: root.target && root.target.maximized ? "restore.svg" : "maximize.svg"
            hint: [root.target && root.target.maximized ? qsTr("还原") : qsTr("放大"), Cerdr.shortcuts["panel.maximize"]].filter(s => s).join("  ")
            onClicked: root.target.maximized = !root.target.maximized
        }
        Button {
            objectName: "closePanel"
            visible: root.pages.length === 0  // 标签页上各有一个
            icon: "close.svg"
            hint: qsTr("关闭")
            onClicked: root.target.close()
        }
    }
}
