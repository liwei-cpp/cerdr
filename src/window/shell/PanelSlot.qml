import QtQuick
import Cerdr
import Cerdr.Shell

// 一个面板的位置，内容和标题栏由 PanelHost 加载。
Rectangle {
    id: slot

    required property PanelInfo panel
    readonly property alias host: loader

    color: Cerdr.theme.background

    PanelHost {
        id: loader
        anchors { fill: parent; topMargin: bar.height }
        info: slot.panel  // 不能只写 panel，那是 PanelHost 自己的属性
        onCloseRequested: Shell.closePanel(slot.panel)
        onRestartRequested: Shell.restartPanel(slot.panel)
        onFailed: message => Cerdr.notify(message)
    }
    // 高度由标题栏自己决定
    Loader {
        id: bar
        active: slot.panel.titled
        width: parent.width
        height: item && item.panel ? item.panel.implicitHeight : 0
        sourceComponent: PanelHost { info: Shell.bar(slot.panel) }
    }
    Text {
        visible: !loader.panel
        anchors.centerIn: loader
        width: Math.min(implicitWidth, parent.width - 24)
        wrapMode: Text.Wrap
        text: loader.problem
        textFormat: Text.PlainText
        color: Cerdr.theme.textDim
        font.pixelSize: Cerdr.theme.fontSize
    }
}
