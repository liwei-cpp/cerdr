import QtQuick
import Cerdr

// 增加和删除的行数
Row {
    property int added
    property int removed
    spacing: 6
    Text {
        visible: parent.added > 0
        text: "+" + parent.added
        color: Cerdr.theme.done
        font.pixelSize: Cerdr.theme.smallFontSize
    }
    Text {
        visible: parent.removed > 0
        text: "−" + parent.removed
        color: Cerdr.theme.error
        font.pixelSize: Cerdr.theme.smallFontSize
    }
}
