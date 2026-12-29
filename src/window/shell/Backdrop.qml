import QtQuick
import Cerdr.Shell

// 面板后面的图片。what 是 { path, fit }，没有图片时为空
Image {
    property var what: null
    readonly property var modes: ({ cover: Image.PreserveAspectCrop, contain: Image.PreserveAspectFit, stretch: Image.Stretch, tile: Image.Tile })

    visible: !!what && !!what.path
    source: visible ? Shell.picture(what.path) : ""
    fillMode: what && modes[what.fit] !== undefined ? modes[what.fit] : Image.PreserveAspectCrop
    clip: fillMode === Image.PreserveAspectCrop
    asynchronous: true
    mipmap: true  // 缩得很小时不出现锯齿
}
