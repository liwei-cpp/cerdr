import QtQuick
import Cerdr

// 部件中的一行文字。look 是所在部件的 look；样式没有写的用这里给出的
Text {
    property Look look: null
    property bool detail: false  // 次要的文字，较淡较小
    property color ink: detail ? Cerdr.theme.textDim : Cerdr.theme.textStrong
    property var meaning: undefined  // 有特别含义的颜色，例如错误，样式不改变它
    property real size: detail ? Cerdr.theme.smallFontSize : Cerdr.theme.fontSize

    textFormat: Text.PlainText
    color: meaning ?? (detail ? look?.detail : look?.text) ?? ink
    font {
        // 部件的字号说的是主要的文字，其它的跟着变大或变小
        pixelSize: Math.max(6, size + (look ? look.larger : 0))
        family: look ? look.family : Application.font.family
        weight: look ? look.boldness : Font.Normal
        letterSpacing: look ? look.gaps : 0
    }
}
