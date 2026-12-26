import QtQuick
import Cerdr
import Cerdr.Shell

// 按切分树摆放一组面板。怎样切分由后台决定，这里只计算像素；树的格式见 docs/protocol.md。
Item {
    id: root

    required property var model  // 其中每一项是 PanelInfo
    required property var tree
    // 树中 content 处显示的内容，例如窗口中的各个工作区
    default property alias content: center.data
    property bool adjustable: false  // 可以拖动分界线和面板
    property var resizing: null      // 正在拖动分界线：path 是哪一层，sizes 是其中每一份现在的大小

    signal resized(var path, var sizes)
    signal dragged(PanelInfo info, point scene)
    signal dragEnded(bool dropped)

    readonly property int maximized: root.model.items.findIndex(p => p.maximized)  // 占满整个区域的面板
    // rects：面板 → 位置；main：主体（排成标签页时有几个），每一层都是第一个没有指定大小的。
    // dividers：可以拖动的分界线。还没有树时 content 占满，例如连接失败时要显示提示
    readonly property var places: {
        return arrange(tree)
    }
    function arrange(tree) {
        const all = Qt.rect(0, 0, width, height), found = { rects: {}, main: [], dividers: [], content: all }
        if (Object.keys(tree).length > 0) place(tree, all, [], true, found)
        return found
    }

    // 整个窗口共用的面板没有编号，用次序表示
    function keyOf(panel, index) { return panel.id || String(index) }

    // 在一个方向上希望的大小，0 表示分享其余的空间。大于 1 是像素，否则是比例
    function extent(node, vertical, total) {
        const size = (vertical ? node.height : node.width) || 0
        if (size > 0) return size > 1 ? size : size * total
        const across = vertical ? node.row : node.column
        return across ? Math.max(...across.map(n => extent(n, vertical, total))) : 0
    }
    // 一份至少有多大，all 是它和旁边的平均大小
    function least(vertical, all) { return Math.min(vertical ? 28 : 80, Math.floor(all)) }
    // path 是从最外层起，依次在每一层中的次序
    function place(node, r, path, main, found) {
        if (node.content) found.content = r
        const here = node.tabs || (node.panel ? [node.panel] : [])
        for (const panel of here) found.rects[panel] = r
        if (main && here.length > 0) found.main = here
        const parts = node.row || node.column
        if (!parts) return
        const vertical = !!node.column, whole = vertical ? r.height : r.width
        const gaps = parts.map((n, i) => i === parts.length - 1 || n.line === false ? 0 : 1)  // 后面的一条线
        const total = whole - gaps.reduce((a, b) => a + b, 0)
        const wanted = parts.map(n => extent(n, vertical, whole))
        const sum = wanted.reduce((a, b) => a + b, 0), free = wanted.filter(w => w === 0).length
        // 给没有指定大小的留出地方：其中有按像素的时留 40%，否则只要能看见。都指定了大小时，按比例占满
        const pixels = parts.some(n => extent(n, vertical, 1) > 1)
        const most = pixels ? whole * 0.6 : total - free * least(vertical, total / parts.length)
        const scale = free === 0 ? total / sum : Math.min(1, most / sum)
        const share = (total - sum * scale) / Math.max(1, free)
        let passed = 0  // 按没有取整的位置计算，误差不会累积
        let sizes = wanted.map(w => {
            const from = Math.round(passed)
            passed += w === 0 ? share : w * scale
            return Math.round(passed) - from
        })
        if (resizing && String(resizing.path) === String(path) && resizing.sizes.length === sizes.length) sizes = resizing.sizes
        const first = Math.max(0, wanted.indexOf(0))
        let at = 0
        parts.forEach((n, i) => {
            place(n, vertical ? Qt.rect(r.x, r.y + at, r.width, sizes[i]) : Qt.rect(r.x + at, r.y, sizes[i], r.height),
                  path.concat(i), main && i === first, found)
            at += sizes[i]
            if (i < parts.length - 1)
                found.dividers.push({ path: path, index: i, sizes: sizes, vertical: vertical,
                                      rect: vertical ? Qt.rect(r.x, r.y + at, r.width, 1) : Qt.rect(r.x + at, r.y, 1, r.height) })
            at += gaps[i]
        })
    }

    // 其中的 PanelHost，主体在前
    function hosts() {
        const list = []
        for (let i = 0; i < repeater.count; ++i) {
            const slot = repeater.itemAt(i)
            if (slot && places.main.includes(slot.key)) list.unshift(slot.host)
            else if (slot) list.push(slot.host)
        }
        return list
    }

    Rectangle {  // 从面板之间露出来的线
        visible: !!(root.tree.row || root.tree.column)
        anchors.fill: parent
        color: Cerdr.theme.border
    }
    Item {
        id: center
        x: root.places.content.x
        y: root.places.content.y
        width: root.places.content.width
        height: root.places.content.height
    }
    Repeater {
        id: repeater
        model: root.model
        PanelSlot {
            id: part
            required property int index
            readonly property string key: root.keyOf(panel, index)
            readonly property bool large: root.maximized === index
            readonly property rect own: root.places.rects[key] || Qt.rect(0, 0, 0, 0)
            readonly property rect place: large ? Qt.rect(0, 0, root.width, root.height) : own
            Binding {
                target: part.panel
                property: "size"
                value: Qt.size(part.own.width, part.own.height)
            }
            visible: !panel.hidden
            movable: root.adjustable && root.maximized < 0 && root.model.count > 1
            onDragged: (info, scene) => root.dragged(info, scene)
            onDragEnded: dropped => root.dragEnded(dropped)
            x: place.x
            y: place.y
            width: place.width
            height: place.height
        }
    }
    // 模型是数量：拖动时位置不断变化，不能因此重新建立正在拖动的那个
    Repeater {
        model: root.adjustable && root.maximized < 0 ? root.places.dividers.length : 0
        MouseArea {
            id: divider
            required property int index
            readonly property var line: root.places.dividers[index]
            readonly property bool vertical: !!line && line.vertical  // 上下拖动
            readonly property rect wide: !line ? Qt.rect(0, 0, 0, 0)
                : vertical ? Qt.rect(line.rect.x, line.rect.y - 3, line.rect.width, 7)
                           : Qt.rect(line.rect.x - 3, line.rect.y, 7, line.rect.height)
            // 按下时的位置和大小。拖动时自己留在原处，只有画出来的线移动，否则鼠标的坐标会受影响
            property var start: null
            readonly property rect place: start ? start.place : wide

            objectName: "divider"
            x: place.x
            y: place.y
            width: place.width
            height: place.height
            preventStealing: true
            cursorShape: vertical ? Qt.SplitVCursor : Qt.SplitHCursor

            onPressed: e => start = { at: vertical ? e.y : e.x, sizes: line.sizes, path: line.path, index: line.index, place: Qt.rect(wide.x, wide.y, wide.width, wide.height) }
            onPositionChanged: e => {
                if (!start) return
                const i = start.index  // 在那一层中的次序，不是全部分界线中的
                const sizes = start.sizes.slice(), both = sizes[i] + sizes[i + 1]
                const least = root.least(vertical, both / 2)
                const moved = Math.round((vertical ? e.y : e.x) - start.at)
                sizes[i] = Math.max(least, Math.min(both - least, start.sizes[i] + moved))
                sizes[i + 1] = both - sizes[i]
                root.resizing = { path: start.path, sizes: sizes }
            }
            onReleased: {
                start = null
                if (root.resizing) root.resized(root.resizing.path, root.resizing.sizes)
            }
            onCanceled: {
                start = null
                root.resizing = null
            }

            HoverHandler { id: over }  // MouseArea 拖到外面以后，要离开再回来才算在上面
            Rectangle {
                objectName: "dividerLine"
                visible: over.hovered || divider.pressed
                x: divider.vertical ? 0 : divider.wide.x - divider.x + 2
                y: divider.vertical ? divider.wide.y - divider.y + 2 : 0
                width: divider.vertical ? parent.width : 3
                height: divider.vertical ? 3 : parent.height
                color: Cerdr.theme.accent
            }
        }
    }
}
