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
    Part {
        name: "popup"
        anchors { right: parent.right; top: parent.top; margins: 6 }
        width: Math.min(320, parent.width - 12)
        height: Math.min(content.height + 12, parent.height - 12)
        corner: 8
        fill: Cerdr.theme.popup
        lineWidth: 1
        clip: look.shadow === undefined  // 阴影在它的外面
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
                spacing: items.spacing ?? 0
                boundsBehavior: Flickable.StopAtBounds
                model: root.layouts
                Look { id: items; part: "item" }
                delegate: ListRow {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property string about: modelData.problem || (modelData.missing.length === 0 ? ""
                        : qsTr("没有安装 %1").arg(modelData.missing.map(m => m.mod).join("、")))
                    objectName: "layoutRow-" + modelData.id
                    width: list.width
                    height: Math.max(look.height ?? 0, lines.height + 14)
                    selected: root.selected === index
                    MouseArea {
                        anchors.fill: parent
                        onClicked: root.use(row.modelData)
                    }
                    Column {
                        id: lines
                        anchors { left: parent.left; leftMargin: 10; right: side.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        spacing: 2
                        PartText {
                            look: row.look
                            width: parent.width
                            text: row.modelData.title
                            elide: Text.ElideRight
                            meaning: row.modelData.problem ? Cerdr.theme.textDim : undefined
                        }
                        PartText {
                            look: row.look
                            detail: true
                            objectName: "about-" + row.modelData.id
                            visible: row.about !== ""
                            width: parent.width
                            text: row.about
                            wrapMode: Text.Wrap
                            maximumLineCount: 3
                            elide: Text.ElideRight
                        }
                    }
                    Row {
                        id: side
                        anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                        spacing: 8
                        PartText {
                            look: row.look
                            detail: true
                            visible: row.modelData.current
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("正在使用")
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
            ListRow {
                id: styles
                objectName: "layoutStyles"
                width: parent.width
                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        root.close()
                        Cerdr.call("style.adjust")
                    }
                }
                PartText {
                    look: styles.look
                    anchors { left: parent.left; leftMargin: 10; verticalCenter: parent.verticalCenter }
                    text: qsTr("调整 mod 的样式…")
                }
            }
        }
    }
}
