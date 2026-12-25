import QtQuick
import Cerdr

// 面板的标题栏：换用能做同一件事的另一个 mod，固定使用，放大，关闭。
Panel {
    id: root
    objectName: "panelBar"
    implicitHeight: 28

    readonly property var job: target ? Cerdr.functions[target.function] || null : null
    // 按安装顺序排列，切换之后各项的位置不变
    readonly property var choices: job ? Cerdr.mods.filter(m => job.providers.includes(m.id)) : []
    readonly property string modTitle: {
        const m = choices.find(m => m.id === root.target.mod)
        return m ? m.title : ""
    }
    readonly property bool pinned: job !== null && job.pinned === target.mod
    property var pointed: null  // 鼠标所在的按钮

    component Button: Rectangle {
        id: button
        property string hint
        property url icon
        signal pressed

        width: 26
        height: 22
        radius: 4
        color: area.hovered ? Cerdr.theme.raised : "transparent"
        HoverHandler {
            id: area
            onHoveredChanged: if (hovered) root.pointed = button
                              else if (root.pointed === button) root.pointed = null
        }
        Component.onDestruction: if (root.pointed === button) root.pointed = null
        TapHandler { onTapped: button.pressed() }
        Image {
            anchors.centerIn: parent
            source: button.icon
            sourceSize: Qt.size(14, 14)
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Cerdr.theme.sidebar
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Cerdr.theme.border
        }
    }

    // 左边：只有一个 mod 能做时是标题，否则列出它们
    Text {
        id: name
        visible: root.choices.length < 2
        x: 12
        width: Math.min(implicitWidth, right.x - x - pin.width - 6)
        anchors.verticalCenter: parent.verticalCenter
        text: root.target ? root.target.title : ""
        textFormat: Text.PlainText
        elide: Text.ElideRight
        color: Cerdr.theme.text
        font.pixelSize: Cerdr.theme.smallFontSize
    }
    ListView {
        id: tabs
        visible: root.choices.length > 1
        anchors { left: parent.left; leftMargin: 6; top: parent.top; bottom: parent.bottom }
        width: Math.min(contentWidth, right.x - x - pin.width - 6)
        orientation: ListView.Horizontal
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        spacing: 2
        model: root.choices
        delegate: Item {
            id: tab
            required property var modelData
            readonly property bool current: modelData.id === root.target.mod
            objectName: "use-" + modelData.id
            width: label.implicitWidth + 16
            height: tabs.height
            Rectangle {
                anchors { fill: parent; topMargin: 3; bottomMargin: 3 }
                radius: 4
                color: tab.current ? Cerdr.theme.accentBackground : over.hovered ? Cerdr.theme.raised : "transparent"
            }
            HoverHandler { id: over }
            TapHandler { onTapped: if (!tab.current) Cerdr.switchMod(root.target, tab.modelData.id) }
            Text {
                id: label
                anchors.centerIn: parent
                text: tab.modelData.title
                textFormat: Text.PlainText
                color: tab.current ? Cerdr.theme.textStrong : Cerdr.theme.text
                font.pixelSize: Cerdr.theme.smallFontSize
            }
        }
    }

    // 说的是用哪个 mod，因此跟在 mod 的名称后面；右边的几个按钮对所有面板都一样
    Button {
        id: pin
        objectName: "pin"
        visible: root.choices.length > 1 || (root.job !== null && root.job.pinned !== "")  // 固定的那个可能已经卸载
        x: (tabs.visible ? tabs.x + tabs.width : name.x + name.width) + 2
        anchors.verticalCenter: parent.verticalCenter
        icon: root.pinned ? "pinned.svg" : "pin.svg"
        hint: root.pinned ? qsTr("总是使用“%1”，点击取消").arg(root.modTitle) : qsTr("以后总是使用“%1”").arg(root.modTitle)
        onPressed: Cerdr.pin(root.target.function, root.pinned ? "" : root.target.mod)
    }
    Text {
        id: hint
        objectName: "barHint"
        visible: text !== "" && x > pin.x + pin.width
        anchors { right: right.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
        text: root.pointed ? root.pointed.hint : ""
        textFormat: Text.PlainText
        color: Cerdr.theme.textDim
        font.pixelSize: Cerdr.theme.smallFontSize
    }
    Row {
        id: right
        anchors { right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter }
        Button {
            objectName: "maximize"
            visible: root.workspace !== null && root.workspace.panels.count > 1
            icon: root.target && root.target.maximized ? "restore.svg" : "maximize.svg"
            hint: [root.target && root.target.maximized ? qsTr("还原") : qsTr("放大"), Cerdr.shortcuts["panel.maximize"]].filter(s => s).join("  ")
            onPressed: root.target.maximized = !root.target.maximized
        }
        Button {
            objectName: "closePanel"
            icon: "close.svg"
            hint: qsTr("关闭")
            onPressed: Cerdr.closePanel(root.target)
        }
    }
}
