import QtQuick
import Cerdr
import Cerdr.Shell

// 按区域摆放一组面板：左、右、下各占一边，上方是一条工具栏，同一区域中的平分；其余空间是 main。
Item {
    id: root

    required property var model  // 其中每一项是 PanelInfo
    // main 区域中的其它内容，例如窗口中的各个工作区
    default property alias content: center.data
    property bool hasContent: false

    readonly property int maximized: root.model.items.findIndex(p => p.maximized)  // 占满整个区域的面板
    readonly property var places: {
        const groups = { left: [], right: [], top: [], bottom: [], main: [] }
        const items = root.model.items
        items.forEach((p, i) => groups[groups[p.area] ? p.area : "right"].push(i))
        const extent = (area, normal, limit) => groups[area].length === 0 ? 0
            : Math.min(limit, Math.max(...groups[area].map(i => items[i].size || normal)))
        const left = extent("left", 250, width / 2), right = extent("right", width * 0.4, width * 0.6)
        const bottom = extent("bottom", height * 0.35, height * 0.6)
        const line = 1  // 面板与中间之间留一条线，左侧除外
        const top = extent("top", 34, height / 2), below = top && top + line
        const middle = Qt.rect(left, below, width - left - (right && right + line), height - below - (bottom && bottom + line))
        const rects = []
        const split = (area, r, vertical) => {
            const list = groups[area], n = list.length + (area === "main" && root.hasContent ? 1 : 0)
            const step = ((vertical ? r.height : r.width) + line) / n
            list.forEach((index, i) => {
                const at = Math.round(step * (n - list.length + i))
                const end = Math.round(step * (n - list.length + i + 1)) - line
                rects[index] = vertical ? Qt.rect(r.x, r.y + at, r.width, end - at) : Qt.rect(r.x + at, r.y, end - at, r.height)
            })
            return n ? Math.round(step) - line : 0
        }
        split("left", Qt.rect(0, 0, left, height), true)
        split("right", Qt.rect(width - right, below, right, height - below), true)
        split("top", Qt.rect(left, 0, width - left, top), true)
        split("bottom", Qt.rect(middle.x, height - bottom, middle.width, bottom), false)
        const first = split("main", middle, false)
        if (maximized >= 0) rects[maximized] = Qt.rect(0, 0, width, height)
        return { rects: rects, center: Qt.rect(middle.x, middle.y, first, middle.height), lines: right || top || bottom || groups.main.length > 1 }
    }

    // 其中的 PanelHost，按 main 在前的顺序
    function hosts() {
        const list = []
        for (let i = 0; i < repeater.count; ++i)
            if (repeater.itemAt(i)) list.push(repeater.itemAt(i).host)
        return list.sort((a, b) => (b.info.area === "main") - (a.info.area === "main"))
    }

    Rectangle {  // 从面板之间露出来的线
        visible: !!root.places.lines
        anchors.fill: parent
        color: Cerdr.theme.border
    }
    Item {
        id: center
        x: root.places.center.x
        y: root.places.center.y
        width: root.hasContent ? root.places.center.width : 0
        height: root.places.center.height
    }
    Repeater {
        id: repeater
        model: root.model
        PanelSlot {
            required property int index
            readonly property rect place: root.places.rects[index] || Qt.rect(0, 0, 0, 0)
            visible: root.maximized < 0 || root.maximized === index
            x: place.x
            y: place.y
            width: place.width
            height: place.height
        }
    }
}
