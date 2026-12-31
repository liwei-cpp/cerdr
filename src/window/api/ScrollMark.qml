import QtQuick
import Cerdr

// 可以滚动的内容右边的一条，说明现在看到哪一部分。放在它的旁边，不是里面；内容不够长时不显示
Rectangle {
    id: root
    required property Flickable area

    visible: area.visible && area.contentHeight > area.height
    x: area.x + area.width - width - 2
    y: area.y + area.visibleArea.yPosition * area.height
    width: 6
    height: Math.max(24, area.visibleArea.heightRatio * area.height)
    radius: width / 2
    color: Cerdr.theme.scrollbar
}
