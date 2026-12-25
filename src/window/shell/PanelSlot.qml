import QtQuick
import Cerdr
import Cerdr.Shell

// 一个面板的位置，内容由 PanelHost 加载。
Rectangle {
    id: slot

    required property PanelInfo panel
    readonly property alias host: loader

    color: Cerdr.theme.background

    PanelHost {
        id: loader
        anchors.fill: parent
        info: slot.panel  // 不能只写 panel，那是 PanelHost 自己的属性
        onCloseRequested: Shell.closePanel(slot.panel)
        onRestartRequested: Shell.restartPanel(slot.panel)
        onFailed: message => Cerdr.notify(message)
    }
    Text {
        visible: !loader.panel
        anchors.centerIn: parent
        width: Math.min(implicitWidth, parent.width - 24)
        wrapMode: Text.Wrap
        text: loader.problem
        textFormat: Text.PlainText
        color: Cerdr.theme.textDim
        font.pixelSize: Cerdr.theme.fontSize
    }
}
