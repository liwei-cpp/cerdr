import QtQuick
import Cerdr

// 可以显示在面板外面的内容，例如菜单，用于很窄的面板。写在面板里，home 是写在哪里：键盘在其中时，窗口当作仍在那个面板里
FocusScope {
    id: root
    property Item home: null

    // 移到整个窗口的最上层，或者回到面板里。同时改变 anchors 和坐标，因此在显示之前调用
    function moveOut(on) { parent = on ? home.Window.contentItem : home }

    Component.onCompleted: home = parent
}
