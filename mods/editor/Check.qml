import QtQuick
import Cerdr

// 语法检查的结果：有几处错误，点击转到下一处；或者为什么不能检查，点击显示说明。没有这种语言的支持时不占地方
Item {
    id: root
    property var check: null
    signal next()
    signal explain()

    readonly property string stage: check ? check.state : ""
    readonly property int errors: check ? check.errors : 0
    readonly property int warnings: check ? check.warnings : 0
    readonly property bool useful: errors + warnings > 0 || (stage !== "ready" && stage !== "starting")

    visible: check !== null
    height: visible ? 30 : 0
    width: visible ? name.implicitWidth + 20 : 0

    Part {
        id: box
        name: "tab"
        hovered: mouse.containsMouse
        anchors { fill: parent; topMargin: 3; bottomMargin: 3 }
        corner: 4
        fill: hovered ? Cerdr.theme.raised : "transparent"
    }
    PartText {
        id: name
        objectName: "editorCheck"
        look: box.look
        detail: !root.useful
        meaning: root.errors > 0 ? Cerdr.theme.error : root.warnings > 0 || root.stage === "ended" ? Cerdr.theme.waiting : undefined
        ink: root.useful ? Cerdr.theme.text : Cerdr.theme.textDim
        anchors.centerIn: parent
        text: root.errors > 0 && root.warnings > 0 ? qsTr("%1 个错误，%2 个警告").arg(root.errors).arg(root.warnings)
            : root.errors > 0 ? qsTr("%1 个错误").arg(root.errors)
            : root.warnings > 0 ? qsTr("%1 个警告").arg(root.warnings)
            : root.stage === "ready" ? qsTr("没有错误")
            : root.stage === "starting" ? qsTr("正在检查…")
            : root.stage === "missing" ? qsTr("没有安装 %1").arg(root.check.program)
            : root.stage === "unbuilt" ? qsTr("编译一次以后才能检查")
            : root.stage === "ended" ? qsTr("%1 没有运行").arg(root.check.program) : ""
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        enabled: root.useful
        hoverEnabled: root.useful
        onClicked: root.errors + root.warnings > 0 ? root.next() : root.explain()
    }
}
