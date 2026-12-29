import QtQuick
import Cerdr

// 列出全部 layout，上下键选择，回车切换。缺少 mod 的可以在这里安装。
Panel {
    id: root
    objectName: "layoutList"

    readonly property var layouts: Cerdr.layouts
    property int selected: Math.max(0, layouts.findIndex(l => l.current))

    focusItem: keys

    function use(layout) {
        if (layout.problem) return  // 下面写着原因
        close()
        if (!layout.current) Cerdr.call("layout.use", { name: layout.id })
        else if (layout.missing.length > 0) Cerdr.call("layout.install", { name: layout.id })
    }
    function move(step) {
        selected = Math.max(0, Math.min(layouts.length - 1, selected + step))
        list.positionViewAtIndex(selected, ListView.Contain)
    }

    MouseArea {  // 点击列表以外的地方关闭
        anchors.fill: parent
        onClicked: root.close()
        onWheel: {}
    }
    Item {
        id: keys
        objectName: "layoutKeys"
        Keys.onUpPressed: root.move(-1)
        Keys.onDownPressed: root.move(1)
        Keys.onReturnPressed: root.use(root.layouts[root.selected])
        Keys.onEnterPressed: root.use(root.layouts[root.selected])
        Keys.onEscapePressed: root.close()
    }
    Rectangle {
        anchors { right: parent.right; top: parent.top; margins: 6 }
        width: Math.min(320, parent.width - 12)
        height: Math.min(content.height + 12, parent.height - 12)
        radius: 8
        color: Cerdr.theme.popup
        border { color: Cerdr.theme.border; width: 1 }
        clip: true
        MouseArea { anchors.fill: parent }

        Column {
            id: content
            x: 6; y: 6
            width: parent.width - 12

            Text {
                width: parent.width
                leftPadding: 10; topPadding: 6; bottomPadding: 8
                text: Cerdr.layout.id ? qsTr("切换 layout") : qsTr("切换 layout（正常打开时生效）")
                color: Cerdr.theme.textDim
                font.pixelSize: Cerdr.theme.smallFontSize
            }
            ListView {
                id: list
                width: parent.width
                height: Math.min(contentHeight, root.height - 60 - styles.height)  // 放不下时可以滚动
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: root.layouts
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property string about: modelData.problem || (modelData.missing.length === 0 ? ""
                        : qsTr("没有安装 %1").arg(modelData.missing.map(m => m.mod).join("、")))
                    objectName: "layoutRow-" + modelData.id
                    width: list.width
                    height: lines.height + 14
                    radius: 4
                    color: root.selected === index ? Cerdr.theme.accentBackground : hover.hovered ? Cerdr.theme.hover : "transparent"
                    HoverHandler { id: hover }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: root.use(row.modelData)
                    }
                    Column {
                        id: lines
                        anchors { left: parent.left; leftMargin: 10; right: side.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        spacing: 2
                        Text {
                            width: parent.width
                            text: row.modelData.title
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: row.modelData.problem ? Cerdr.theme.textDim : Cerdr.theme.textStrong
                            font.pixelSize: Cerdr.theme.fontSize
                        }
                        Text {
                            objectName: "about-" + row.modelData.id
                            visible: row.about !== ""
                            width: parent.width
                            text: row.about
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            maximumLineCount: 3
                            elide: Text.ElideRight
                            color: Cerdr.theme.textDim
                            font.pixelSize: Cerdr.theme.smallFontSize
                        }
                    }
                    Row {
                        id: side
                        anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                        spacing: 8
                        Text {
                            visible: row.modelData.current
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("正在使用")
                            color: Cerdr.theme.textDim
                            font.pixelSize: Cerdr.theme.smallFontSize
                        }
                        TextButton {
                            objectName: "install-" + row.modelData.id
                            visible: row.modelData.missing.length > 0
                            text: qsTr("安装…")
                            onClicked: {
                                root.close()
                                Cerdr.call("layout.install", { name: row.modelData.id })
                            }
                        }
                    }
                }
            }
            Rectangle {
                width: parent.width
                height: 1
                color: Cerdr.theme.border
            }
            Rectangle {
                id: styles
                objectName: "layoutStyles"
                width: parent.width
                height: 34
                radius: 4
                color: over.hovered ? Cerdr.theme.hover : "transparent"
                HoverHandler { id: over }
                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        root.close()
                        Cerdr.call("style.adjust")
                    }
                }
                Text {
                    anchors { left: parent.left; leftMargin: 10; verticalCenter: parent.verticalCenter }
                    text: qsTr("调整 mod 的样式…")
                    color: Cerdr.theme.textStrong
                    font.pixelSize: Cerdr.theme.fontSize
                }
            }
        }
    }
}
