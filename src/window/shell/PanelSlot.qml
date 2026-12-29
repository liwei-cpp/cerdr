import QtQuick
import QtQuick.Effects
import Cerdr
import Cerdr.Shell

// 一个面板的位置，内容和标题栏由 PanelHost 加载。底色、边框、圆角和后面的图片都在这里画。
Item {
    id: slot

    required property PanelInfo panel
    readonly property alias host: loader
    property bool movable: false  // 可以抓住标题栏拖到别处
    property bool bare: false     // 没有底色、边框和圆角，例如盖在工作区上面的
    property var image: null      // 后面的图片，见 Backdrop

    signal dragged(PanelInfo info, point scene)
    signal dragEnded(bool dropped)

    function baseOf(host) {
        return host && host.panel && host.panel.background.valid ? host.panel.background : Cerdr.theme.background
    }

    // 连同其中的全部内容裁成圆角，不需要 mod 配合。软件绘制时做不到
    readonly property bool rounded: !bare && Cerdr.theme.radius > 0 && GraphicsInfo.api !== GraphicsInfo.Software
    layer.enabled: rounded
    layer.effect: MultiEffect {
        maskEnabled: true
        maskSource: mask
        maskThresholdMin: 0.5
        maskSpreadAtMin: 1
    }
    Item {
        id: mask
        visible: false
        layer.enabled: slot.rounded
        width: slot.width
        height: slot.height
        Rectangle { anchors.fill: parent; radius: Cerdr.theme.radius }
    }

    Backdrop {
        anchors.fill: parent
        what: slot.image
    }
    Rectangle {
        objectName: "panelBase"
        visible: !slot.bare
        anchors { fill: parent; topMargin: bar.height }
        color: slot.baseOf(loader)
    }
    Rectangle {
        visible: !slot.bare && bar.height > 0
        width: parent.width
        height: bar.height
        color: slot.baseOf(bar.item)
    }
    PanelHost {
        id: loader
        anchors { fill: parent; topMargin: bar.height }
        info: slot.panel  // 不能只写 panel，那是 PanelHost 自己的属性
        onCloseRequested: Shell.closePanel(slot.panel)
        onRestartRequested: Shell.restartPanel(slot.panel)
        onFailed: message => Cerdr.notify(message)
        substitute: unusable
        Unusable {
            id: unusable
            anchors.fill: parent
            host: loader
        }
    }
    // 高度由标题栏自己决定
    Loader {
        id: bar
        active: slot.panel.titled
        width: parent.width
        height: item && item.panel ? item.panel.implicitHeight : 0
        sourceComponent: PanelHost { info: Shell.bar(slot.panel) }

        DragHandler {
            id: drag
            property PanelInfo grabbed: null
            property bool dropped: true
            enabled: slot.movable
            target: null
            cursorShape: Qt.ClosedHandCursor
            onActiveChanged: {
                if (!active) return slot.dragEnded(dropped)
                const at = centroid.pressPosition, own = bar.item.panel
                dropped = true
                grabbed = own && own.panelAt ? own.panelAt(at.x, at.y) : slot.panel  // 标签页上按住的不一定是正在显示的
            }
            onCanceled: dropped = false
            onCentroidChanged: if (active && grabbed) slot.dragged(grabbed, centroid.scenePosition)
        }
    }
    Rectangle {  // 没有间距时，面板之间是 PanelArea 画的线
        objectName: "panelBorder"
        visible: !slot.bare && Cerdr.theme.gap > 0
        anchors.fill: parent
        radius: slot.rounded ? Cerdr.theme.radius : 0
        color: "transparent"
        border { width: 1; color: Cerdr.theme.border }
    }
    // layout 的效果画在上层，例如运行时的动画。整个窗口共用的面板没有
    Repeater {
        model: slot.panel.workspace ? Shell.effects : []
        PanelHost {
            required property string modelData
            covering: Qt.size(slot.width, slot.height)
            info: Shell.effect(slot.panel, modelData)
        }
    }
}
