import QtQuick
import Cerdr

// 设置。layout 和样式各有自己的界面，从这里打开，关掉以后回到这里；其余的选了就写进 settings.json，立即生效。
Panel {
    id: root
    objectName: "settings"

    readonly property Workspace workspace: Cerdr.workspaces.current
    readonly property var layout: Cerdr.layouts.find(l => l.current) || null
    readonly property bool adjusted: Cerdr.layout.adjusted || (workspace !== null && workspace.adjusted)
    readonly property var sounds: Cerdr.settings.sounds
    property bool naming: false  // 正在输入新 layout 的名称

    focusItem: naming ? field : keys
    onAdjustedChanged: if (!adjusted) stopNaming()

    function startNaming() {
        field.text = ""
        naming = true
        field.forceActiveFocus()
    }
    function stopNaming() {
        if (!naming) return
        naming = false
        keys.forceActiveFocus()
    }

    Item {
        id: keys
        Keys.onEscapePressed: root.close()
    }

    component Heading: PartText {
        look: popup.box.look
        width: parent.width
        topPadding: 6
        bottomPadding: 4
        font.weight: Font.DemiBold
    }
    // 一项：左边是名称，右边是写在里面的控件
    component Entry: Item {
        id: entry
        property string text
        property string note  // 名称下面的说明，可以没有
        default property alias controls: side.data
        width: parent.width
        height: note ? 58 : 38
        Column {
            anchors { left: parent.left; right: side.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
            spacing: 2
            PartText {
                look: popup.box.look
                width: parent.width
                text: entry.text
                elide: Text.ElideRight
            }
            PartText {
                look: popup.box.look
                detail: true
                visible: entry.note !== ""
                width: parent.width
                text: entry.note
                elide: Text.ElideRight
            }
        }
        Row {
            id: side
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: 8
        }
    }
    component Note: PartText {
        look: popup.box.look
        detail: true
        anchors.verticalCenter: parent.verticalCenter
        elide: Text.ElideRight
    }

    PopupBox {
        id: popup
        anchors.fill: parent
        boxWidth: Math.min(520, width - 48)
        onPressedOutside: root.close()

        Heading { text: qsTr("外观") }
        Entry {
            text: qsTr("layout")
            Note {
                objectName: "settingsLayout"
                width: Math.min(implicitWidth, 240)
                text: root.layout ? root.layout.title : ""
            }
            TextButton {
                objectName: "chooseLayout"
                text: qsTr("更换…")
                onClicked: root.openAbove("layout.choose")
            }
        }
        Entry {
            objectName: "settingsPlaces"
            visible: root.adjusted
            text: qsTr("面板的摆放，你调整过")
            TextButton {
                objectName: "restoreLayout"
                text: qsTr("恢复")
                onClicked: Cerdr.call("layout.restore")
            }
            TextButton {
                objectName: "saveLayout"
                visible: Cerdr.layout.adjusted
                text: qsTr("另存为新的 layout…")
                onClicked: root.naming ? root.stopNaming() : root.startNaming()
            }
        }
        InputField {
            id: field
            objectName: "layoutName"
            visible: root.naming
            width: parent.width
            height: 32
            hint: qsTr("新 layout 的名称，按回车保存")
            Keys.onEscapePressed: root.stopNaming()
            onAccepted: {
                const name = text.trim()
                if (name === "") return
                root.stopNaming()
                Cerdr.call("layout.save", { name: name })
            }
        }
        Entry {
            text: qsTr("mod 的样式")
            TextButton {
                objectName: "adjustStyles"
                text: qsTr("调整…")
                onClicked: root.openAbove("style.adjust")
            }
        }
        Entry {
            text: qsTr("另外的 mod 和 layout")
            TextButton {
                objectName: "managePackages"
                text: qsTr("安装和更新…")
                onClicked: Cerdr.call("package.manage")
            }
        }

        Item { width: 1; height: 8 }
        Rectangle { width: parent.width; height: 1; color: Cerdr.theme.border }
        Item { width: 1; height: 8 }

        Heading { text: qsTr("使用") }
        Entry {
            text: qsTr("界面的语言")
            note: qsTr("重新打开窗口后生效")
            TextButton {
                id: language
                objectName: "chooseLanguage"
                // 每种语言用它自己的文字写，选错了也能找回来
                readonly property var all: [{ id: "", name: qsTr("跟随系统") }].concat(Cerdr.interfaceLanguages)
                readonly property string now: Cerdr.settings.language || ""
                readonly property var used: all.find(l => l.id === now)
                text: (used ? used.name : now) + "  ▾"
                onClicked: languages.openBelow(language, all.map(l => (
                    { text: l.name, checked: l.id === now, run: () => Cerdr.changeSetting("language", l.id || null) })))
            }
        }
        Entry {
            text: qsTr("键盘给哪个面板")
            ChoiceRow {
                options: [{ value: "click", text: qsTr("单击的"), name: "focus-click" }, { value: "hover", text: qsTr("鼠标所在的"), name: "focus-hover" }]
                value: Cerdr.settings.focus || "click"
                onChosen: value => Cerdr.changeSetting("focus", value === "click" ? null : value)
            }
        }
        Entry {
            text: qsTr("声音")
            // 用户在文件中写了自己的声音文件，不能换成“关”，否则写好的就没有了
            Note {
                objectName: "ownSounds"
                visible: typeof root.sounds === "object"
                text: qsTr("写在 settings.json 中")
            }
            ChoiceRow {
                visible: typeof root.sounds !== "object"
                options: [{ value: true, text: qsTr("开"), name: "sounds-on" }, { value: false, text: qsTr("关"), name: "sounds-off" }]
                value: root.sounds !== false
                // “开”是去掉这一项，而不是写 true：那是指自带的声音，会盖掉 layout 的
                onChosen: value => Cerdr.changeSetting("sounds", value ? null : false)
            }
        }
    }
    PopupMenu {
        id: languages
        anchors.fill: parent
    }
}
