import QtQuick
import Cerdr

// 正在使用的 layout 中，各个 mod 的样式。选中一项后，可以请 AI 生成、按要求修改、恢复原样，或者换回以前的。
Panel {
    id: root
    objectName: "styleList"

    readonly property var mods: Cerdr.styles.mods
    readonly property var current: Cerdr.layouts.find(l => l.current)
    readonly property bool canAsk: Cerdr.confirm.available  // 安装了 Claude Code
    property string selected: ""

    focusItem: keys

    function about(mod) {
        return mod.from === "user" ? qsTr("你选用的") : mod.from === "layout" ? qsTr("layout 自带")
             : mod.from === "settings" ? qsTr("写在 settings.json") : qsTr("原样")
    }
    // 版本的名称是收起来的时间，例如 20261228-193501
    function timeOf(version) {
        const t = version.match(/^\d{4}(\d\d)(\d\d)-(\d\d)(\d\d)/)
        return t ? t[1] + "-" + t[2] + " " + t[3] + ":" + t[4] : version
    }
    function move(step) {
        const at = mods.findIndex(m => m.id === selected)
        const to = at < 0 ? 0 : Math.max(0, Math.min(mods.length - 1, at + step))
        selected = mods[to].id
        list.positionViewAtIndex(to, ListView.Contain)
    }
    function report(r) { if (r.error) Cerdr.notify(r.error) }
    function generate(ids) {
        close()
        Cerdr.styles.generate(ids, report)
    }

    MouseArea {  // 点击列表以外的地方关闭
        anchors.fill: parent
        onClicked: root.close()
        onWheel: {}
    }
    Item {
        id: keys
        objectName: "styleKeys"
        Keys.onUpPressed: root.move(-1)
        Keys.onDownPressed: root.move(1)
        Keys.onEscapePressed: root.close()
    }
    Part {
        name: "popup"
        anchors { right: parent.right; top: parent.top; margins: 6 }
        width: Math.min(360, parent.width - 12)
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

            Item {
                id: head
                width: parent.width
                height: 40
                Text {
                    anchors { left: parent.left; leftMargin: 10; right: all.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                    text: root.current ? qsTr("“%1”中 mod 的样式").arg(root.current.title) : qsTr("mod 的样式")
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Cerdr.theme.textDim
                    font.pixelSize: Cerdr.theme.smallFontSize
                }
                TextButton {
                    id: all
                    objectName: "styleAll"
                    anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
                    visible: root.canAsk
                    text: qsTr("全部生成")
                    // 写在设置中的优先，生成了也看不到
                    onClicked: root.generate(root.mods.filter(m => m.from !== "settings").map(m => m.id))
                }
            }
            ListView {
                id: list
                width: parent.width
                height: Math.min(contentHeight, root.height - 24 - head.height - foot.height)  // 放不下时可以滚动
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: root.mods
                spacing: items.spacing ?? 0
                Look { id: items; part: "item" }
                delegate: ListRow {
                    id: row
                    required property var modelData
                    readonly property bool open: root.selected === modelData.id
                    objectName: "styleRow-" + modelData.id
                    width: list.width
                    readonly property real rowHeight: look.height ?? 36
                    height: rowHeight + (open ? actions.height + 10 : 0)
                    selected: open
                    MouseArea {
                        anchors.fill: parent
                        onClicked: root.selected = row.open ? "" : row.modelData.id
                    }
                    Item {
                        id: icon
                        x: 10
                        width: 16; height: row.rowHeight
                        Icon {
                            anchors.centerIn: parent
                            source: row.modelData.icon
                            color: row.look.text ?? Cerdr.theme.icon
                        }
                    }
                    PartText {
                        look: row.look
                        anchors { left: icon.right; leftMargin: 10; right: from.left; rightMargin: 8 }
                        height: row.rowHeight
                        verticalAlignment: Text.AlignVCenter
                        text: row.modelData.title
                        elide: Text.ElideRight
                    }
                    PartText {
                        id: from
                        look: row.look
                        detail: true
                        objectName: "styleFrom-" + row.modelData.id
                        anchors { right: parent.right; rightMargin: 10 }
                        height: row.rowHeight
                        verticalAlignment: Text.AlignVCenter
                        text: root.about(row.modelData)
                    }
                    Flow {
                        id: actions
                        visible: row.open
                        anchors { left: parent.left; right: parent.right; margins: 10 }
                        y: row.rowHeight
                        spacing: 6
                        Text {
                            visible: row.modelData.from === "settings"
                            width: parent.width
                            text: qsTr("在 settings.json 中写了它的样式，所有的 layout 都用它。删除那一项以后才能在这里调整。")
                            wrapMode: Text.Wrap
                            color: Cerdr.theme.text
                            font.pixelSize: Cerdr.theme.smallFontSize
                        }
                        TextButton {
                            objectName: "styleGenerate"
                            visible: root.canAsk && row.modelData.from !== "settings"
                            text: row.modelData.from === "user" ? qsTr("再来一个") : qsTr("生成")
                            onClicked: root.generate([row.modelData.id])
                        }
                        TextButton {
                            objectName: "styleAdjust"
                            visible: root.canAsk && row.modelData.from === "user"
                            text: qsTr("按要求修改")
                            onClicked: {
                                root.close()
                                Cerdr.styles.adjust(row.modelData.id, root.report)
                            }
                        }
                        TextButton {
                            objectName: "styleReset"
                            visible: row.modelData.from === "user"
                            text: qsTr("恢复原样")
                            onClicked: Cerdr.styles.reset(row.modelData.id, root.report)
                        }
                        Text {
                            visible: row.modelData.earlier.length > 0 && row.modelData.from !== "settings"
                            width: parent.width
                            text: qsTr("以前用过的，点击换回：")
                            color: Cerdr.theme.text
                            font.pixelSize: Cerdr.theme.smallFontSize
                        }
                        Repeater {
                            model: row.open && row.modelData.from !== "settings" ? row.modelData.earlier : []
                            Rectangle {
                                id: old
                                required property var modelData
                                required property int index
                                objectName: "styleEarlier-" + index
                                width: when.x + when.implicitWidth + 8
                                height: 26
                                radius: 4
                                color: over.hovered ? Cerdr.theme.selected : Cerdr.theme.raised
                                HoverHandler { id: over }
                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: Cerdr.styles.use(row.modelData.id, old.modelData.version, root.report)
                                }
                                Icon {
                                    id: picture
                                    visible: old.modelData.icon.toString() !== ""
                                    x: 8
                                    anchors.verticalCenter: parent.verticalCenter
                                    source: old.modelData.icon
                                }
                                Text {
                                    id: when
                                    x: picture.visible ? 30 : 8
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: root.timeOf(old.modelData.version)
                                    textFormat: Text.PlainText
                                    color: Cerdr.theme.text
                                    font.pixelSize: Cerdr.theme.smallFontSize
                                }
                            }
                        }
                    }
                }
            }
            Text {
                id: foot
                objectName: "styleNote"
                width: parent.width
                leftPadding: 10; rightPadding: 10; topPadding: 8; bottomPadding: 6
                text: (root.canAsk ? qsTr("由终端里的 Claude Code 生成，使用你的额度。第一次它会问是否信任存放样式的文件夹，要选 Yes，直接按回车会退出。") : qsTr("没有找到 Claude Code，不能生成。"))
                      + (Cerdr.styles.unused.length ? qsTr("这个 layout 还为没有安装的 %1 写了样式，装上以后生效。").arg(Cerdr.styles.unused.join("、")) : "")
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: Cerdr.theme.textDim
                font.pixelSize: Cerdr.theme.smallFontSize
            }
        }
    }
}
