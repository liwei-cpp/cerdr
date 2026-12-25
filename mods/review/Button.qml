import QtQuick
import Cerdr

Rectangle {
    id: root
    property string text
    property bool primary: false
    signal clicked()

    width: label.implicitWidth + 24
    height: 28
    radius: 4
    opacity: enabled ? 1 : 0.5
    color: primary ? (mouse.hovered && enabled ? Cerdr.theme.accent : Cerdr.theme.accentBackground)
                   : mouse.hovered ? Cerdr.theme.selected : Cerdr.theme.raised
    HoverHandler { id: mouse }
    TapHandler { onTapped: root.clicked() }
    Text {
        id: label
        anchors.centerIn: parent
        text: root.text
        color: Cerdr.theme.textStrong
        font.pixelSize: Cerdr.theme.fontSize
    }
}
