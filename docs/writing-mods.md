# 编写 mod

[English](en/writing-mods.md)

供人和 agent 阅读，也包括 layout 和主题的写法。只写目前已经实现的内容，为什么这样设计见 [mod-design.md](mod-design.md)。

## 开始

一个 mod 是一个目录，放在 `~/.config/cerdr/mods/<id>/`，至少有两个文件。保存后立即生效，不需要重新打开窗口。纯 QML 的 mod 不需要编译。

`mod.json`：

```json
{
  "id": "compact-list",
  "cerdr": "1.0",
  "title": "紧凑列表",
  "main": "Main.qml",
  "provides": ["workspace.list"],
  "area": "left",
  "scope": "window"
}
```

`Main.qml` 的根元素必须是 `Panel`：

```qml
import QtQuick
import Cerdr

Panel {
    Text {
        text: Cerdr.workspaces.current ? Cerdr.workspaces.current.label : ""
        color: Cerdr.theme.text
    }
}
```

可以运行的例子：[compact-list](../examples/mods/compact-list)（代替自带的列表）、[pdf-reader](https://github.com/liwei-cpp/cerdr-mods/blob/main/mods/pdf-reader)（独立的阅读器，带有自己的功能和触发规则）、[side-by-side](../examples/mods/side-by-side)（左右对照地显示代码改动，与自带的审阅提供同一个功能，可以在标题栏上切换）、[code-view](../examples/mods/code-view)（查看代码，用 C++ 着色，要先编译），以及自带的 [mods](../mods)。复制到上面的目录就能使用，换一个 `id` 就能修改：

```sh
mkdir -p ~/.config/cerdr/mods     # 后台程序第一次启动时也会建立
cp -r examples/mods/compact-list ~/.config/cerdr/mods/
```

## mod.json

写错的字段会在窗口底部提示，其余的照常使用。

| 字段 | 说明 |
|---|---|
| `id`、`title`、`main` | 必需。`id` 与目录名相同，不能与自带的 mod 重名。只有 `languages` 的 mod 没有界面，不写 `main` |
| `cerdr` | 按哪一版接口编写，现在是 `"cerdr": "1.0"`，见下文“接口的版本” |
| `description` | 能干什么，一两句话。用户在它的面板里按 Ctrl+F1 时显示 |
| `icon` | 图标文件，显示为 16×16，建议用 SVG，颜色写作 `currentColor`，这样在深色和浅色的主题中都看得清。没有时显示名称的首字 |
| `plugin` | C++ 部分的模块名，见下文“C++ 部分” |
| `provides` | 提供的功能，见 [functions](../functions)。可以没有，用户仍能从工具栏和菜单打开 |
| `area` | 建议的位置，由 layout 和用户最终决定：`left`、`main`、`right`（默认）、`top`、`bottom` |
| `scope` | `workspace`（默认）：每个工作区各有一份；`window`：整个窗口共用一份；`panel`：每个面板各有一份，只用于标题栏，见下文 |
| `multiple` | `true` 表示同一个工作区中可以打开多个 |
| `options` | layout 和用户能调整哪些地方，见下文“选项” |
| `parts` | layout 和用户能改变样子的各部分，见下文“部件” |
| `languages` | 语言支持，见下文“语言支持” |
| `minimum` | 至少要多大才好用，同时打开几个时据此决定左右、上下或标签页，例如 `{ "width": 500, "height": 300 }`，默认 320 × 240；显示终端的可以写 `{ "columns": 80, "rows": 12 }` |

### 选项

让 layout 和用户不改代码就能调整样子。没有写在这里的就不能调，因此不必担心影响功能：

```json
"options": {
  "columns": { "type": "int", "default": 2, "min": 1, "max": 6, "description": "分成几列" },
  "mark": { "type": "string", "default": "dot", "values": ["dot", "bar"], "description": "状态用圆点还是左边的竖条表示" },
  "picture": { "type": "path", "default": "", "description": "显示在最上面的图片" }
}
```

- 在 QML 中用 `root.options.columns` 读取，`root` 是 `Panel`。写成绑定就会立即跟着变，不会重新加载 mod。
- 类型有 `string`、`int`、`number`、`bool`、`color` 和 `path`，以及它们的数组，例如 `path[]`。每一项都要有 `default`；`description` 给填写的人看，AI 生成样式时也靠它了解用途。数字可以限定 `min` 和 `max`，文字可以用 `values` 列出能用的几种。
- `path` 是文件，例如图片，可以直接用作 `Image` 或者 `Icon` 的 `source`；`default` 为空表示没有。`path[]` 是一组文件，配合 `Panel` 的 `pick()` 为每个面板固定选一个。
- 颜色和字体不必做成选项，使用 `Cerdr.theme` 就会跟着变。各部分的高度、边框和底色也不必，见下面的“部件”。选项适合内容和摆放，例如显示什么、列表在左边还是上面。

怎样填写见下文“图标、选项和部件”。

### 部件

给界面中的各部分起名字，layout 和用户就能像写 CSS 那样改变它们的底色、边框、高度和文字，不用改代码，也不会影响功能：

```json
"parts": {
  "note": { "description": "写好的意见" },
  "fileRow": { "description": "文件标题行", "like": "item" }
}
```

在 QML 中用 `Part` 代替 `Rectangle`，用 `PartText` 代替 `Text`，写出原来的样子，样式写了的那几项由 cerdr 代替：

```qml
Part {
    id: note
    name: "note"
    hovered: mouse.hovered
    width: parent.width
    height: look.height ?? 32
    corner: 4
    fill: hovered ? Cerdr.theme.hover : Cerdr.theme.raised
    HoverHandler { id: mouse }
    PartText { look: note.look; x: note.look.padding ?? 10; text: "标题" }
    PartText { look: note.look; detail: true; text: "说明" }
}
```

- `Part` 原来的样子写在 `fill`（底色）、`corner`（圆角）、`line` 和 `lineWidth`（边框，默认没有）。不要设置 `color`、`radius` 和 `border`，否则样式不起作用。
- `hovered` 和 `selected` 说明鼠标是否经过、是否选中。`mark` 是选中时靠什么表示：`fill`（默认）、`border` 或者空的。样式没有写选中的样子时，这一项仍用 mod 原来的，否则看不出选中了哪个。
- `look` 是样式写明的内容，名称见下文的表，没有写时是 `undefined`。高度、左右的空白和各项的距离要由 mod 自己使用，例如 `look.height ?? 32`。
- `PartText` 有 `look`、`detail`（次要的文字）、`ink` 和 `size`（原来的颜色和大小）。有特别含义的颜色，例如错误，写在 `meaning` 中，样式不会改变它。
- 能用公用控件的就用，不必自己声明：除了按钮、输入框、弹出的框和列表中的一项（`ListRow`），还有图标按钮（`IconButton`）、标签页和横条。后两种没有做好的控件，把 `Part` 的 `name` 写成 `tab` 或 `bar`。只有自己特有的才另外起名，例如审阅中写好的意见。
- 整个面板就是一个横条时，样式写了底色就让面板的底色透明，否则会叠两层：`background: bar.look.fill === undefined ? Cerdr.theme.sidebar : "transparent"`。
- `like` 是与哪个公用控件相像，没有写的照它的样子；`except` 列出不照着的几项。名称不能与公用控件相同。
- 名称是给别人用的，起了以后不要随便改。

### 功能

功能只说明能干什么、需要什么输入、返回什么，由 mod 在 `provides` 中声明自己能做哪些。自带的见 [functions](../functions)。mod 也可以在自己的 `functions/` 目录中附带新的功能，每个一个文件，名称是 `<id>.json`：

```json
{
  "id": "pdf.view",
  "version": 1,
  "title": "查看 PDF",
  "description": "打开一个 PDF 文件供用户阅读，可以指定从哪一页开始。",
  "agent": true,
  "input": {
    "file": { "type": "path", "required": true },
    "page": { "type": "int", "description": "从 1 开始" }
  }
}
```

| 字段 | 说明 |
|---|---|
| `id`、`version`、`title`、`description`、`input` | 必需。`version` 是整数，从 1 开始；`input` 可以是空对象。准备给别人用的，`id` 前面加上自己的名字，例如 `acme/db.query`，文件是 `functions/acme/db.query.json` |
| `output` | 返回的结果，格式与 `input` 相同。没有时打开面板就算完成 |
| `agent` | `true` 表示适合 agent 使用：它会出现在 `cerdr functions` 中，用户同意后也写入 Claude Code 的说明，`description` 要让 agent 能判断什么时候该用 |

输入和输出的每一项有 `type`、`required`、`default` 和 `description`。类型与选项的相同，另外有 `object`，用 `fields` 说明其中的内容，例如 `object[]`。完整的例子见 [diff.view](../functions/diff.view.json) 和提供它的 [review](../mods/review)。以后只能增加不是必需的字段；要删除字段或者改变含义时，换一个新的 `id`。

agent 和脚本在终端里这样使用：

```sh
cerdr functions                       # 有哪些功能，输入和输出是什么
cerdr call diff.view --repo . --wait  # 打开面板，等待结果
```

一个 mod 可以提供多个功能，但每次只做被调用的那一个，不要顺便做别的。例如 `diff.view` 只查看改动和写意见，不修改文件；`edit.confirm` 只同意，或者拒绝并写意见。用户想修改时另外打开文件，算一次独立的 `text.edit`：用 `Cerdr.trigger("click.path", { path, line })`，由 cerdr 选择能打开它的 mod。这是约定，cerdr 不检查。

提供 [edit.confirm](../functions/edit.confirm.json) 的 mod 在 agent 写入文件之前显示对比，请用户决定。一个 mod 可以同时提供它和 `diff.view`，`input.after` 有值时是前者。例子见 [side-by-side](../examples/mods/side-by-side)。与其它功能不同的是：

- 用 `complete({ accept: true })` 同意写入；写了意见时 `accept` 为 `false`，意见会交给 agent。
- 用户按“同意”的快捷键（Ctrl+Shift+Enter）时，`Panel` 发出信号 `agreed`，用 `onAgreed` 处理，与点击“同意”按钮相同。显示快捷键用 `Cerdr.shortcuts["edit.accept"]`。
- 用户也可能在终端里取消，这时 `call` 变为空。面板此后还会留着，等待下一处修改，因此 `call` 为空时不要让用户再填写，也不算有没提交的内容；`call` 变化时清除上一次的意见。

### 触发规则

点击和按键使用哪个功能，由触发规则决定，mod 可以在自己目录的 `triggers.json` 中附带。例如点击终端里的 PDF 文件名时打开：

```json
[
  { "on": "click.path", "match": "*.pdf", "call": "pdf.view", "input": { "file": "$path" } }
]
```

| `on` | 什么时候 |
|---|---|
| `click.path` | 按住 Ctrl 点击终端里的一个文件。`match` 用通配符限定文件名 |
| `click.folder` | 同上，是一个目录。终端里的目录平时不能点，有了这样的规则才能点 |
| `click.url` | 按住 Ctrl 点击终端里的网址 |
| `key:ctrl+shift+y` | 按下快捷键。与已有的冲突时，mod 附带的不生效 |
| `button` | 按下工具栏中这个功能的按钮 |

| 变量 | 含义 |
|---|---|
| `$path`、`$line`、`$url` | 被点击的文件或目录（绝对路径）、行号、网址 |
| `$pane.cwd`、`$pane.repo` | 正在使用的面板的目录，它所属的 git 仓库的根目录 |

- 变量必须是整个值，不能拼接。没有值时省略这一项；这一项是必需的，就不调用，并说明原因。
- 使用第一条匹配的：先是用户的 `~/.config/cerdr/triggers.json`，然后是 mod 附带的，最后是[自带的](../triggers.json)。`"call": null` 表示不使用这个快捷键，按键交给面板。

### 语言支持

让编辑器能检查一种语言，并且能跳转和补全，只要说明哪些文件用哪个语言服务器（LSP，VS Code 也使用），不用写代码。例如 `mods/lang-python/mod.json`：

```json
{
  "id": "lang-python",
  "title": "Python 语言支持",
  "languages": [{
    "id": "python",
    "extensions": [".py", ".pyi"],
    "server": ["pyright-langserver", "--stdio"],
    "install": "npm install -g pyright"
  }]
}
```

| 字段 | 说明 |
|---|---|
| `id` | 必需。这种语言在 LSP 中的名称 |
| `extensions` | 必需。文件名的结尾，不分大小写 |
| `server` | 必需。程序和参数，用标准输入和输出通信。在文件所在的机器上运行，工作目录是项目的根，因此参数中可以写相对的路径。`{needs}` 换成下面找到的那个文件所在的目录 |
| `needs` | 从文件所在的目录往上直到项目的根，至少要有其中一个文件，否则认为项目还没有编译过，不启动 |
| `unbuiltSign` | 报告的问题中有这段文字时，也认为还没有编译过，这个文件的问题都不显示 |
| `unbuilt` | 还没有编译过时，告诉用户缺少什么、怎样得到 |
| `install` | 没有安装时，告诉用户怎样安装。cerdr 不替用户安装 |

用于检查、说明、跳转和补全，能做哪些由语言服务器自己报告；着色由编辑器完成。几个 mod 都写了同一种文件时，用户安装的优先，其次是先安装的。例子见 [lang-cpp](https://github.com/liwei-cpp/cerdr-mods/blob/main/mods/lang-cpp/mod.json) 和 [lang-qml](https://github.com/liwei-cpp/cerdr-mods/blob/main/mods/lang-qml/mod.json)。

### 能使用的 Qt 模块

除了 `Cerdr`，还可以使用 Qt 的这些 QML 模块，发布的 cerdr 中都有：`QtCore`、`QtQml`、`QtQml.Models`、`QtQuick`、`QtQuick.Controls`、`QtQuick.Dialogs`、`QtQuick.Effects`、`QtQuick.Layouts`、`QtQuick.Particles`、`QtQuick.Pdf`、`QtQuick.Shapes`、`QtQuick.Window`。网页用 `WebPage` 显示，不直接使用 `QtWebEngine`。用了别的，在没有安装它的电脑上打不开。

## C++ 部分

JS 太慢或者做不到的事，例如解析大文件、给代码着色，可以用 C++ 写成 Qt 标准的 QML 模块，在 `Main.qml` 中 `import` 使用。完整的例子见 [code-view](../examples/mods/code-view)，把它的 [CMakeLists.txt](../examples/mods/code-view/CMakeLists.txt) 复制过来，改掉名称就能用。

1. 在 `mod.json` 中写 `"plugin": "CodeView"`。它是模块名，也是编译结果所在的子目录：以大写字母开头，不能以 Qt 或 Cerdr 开头，不能与别的 mod 重名。
2. 类中写 `Q_OBJECT` 和 `QML_ELEMENT`，各占一行。
3. 在 mod 的目录中编译。构建目录以 `.` 开头，cerdr 不会监视它：

```sh
cd ~/.config/cerdr/mods/code-view
cmake -B .build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build .build
```

- 需要安装 Qt 的开发文件，版本不能比 cerdr 使用的新。Qt 更新以后，如果提示需要重新编译，再运行一次上面的命令。
- 只改 QML 时立即生效；C++ 部分重新编译后，要重新打开窗口，终端和 agent 不受影响。
- 不要用 `cp` 直接覆盖正在使用的动态库，窗口会崩溃。先删除旧的再复制；上面的命令已经这样做。
- 动态库不能使用 cerdr 的 C++ 代码。它需要的内容由 QML 通过属性传给它；仍然用 `readFile` 和 `writeFile` 读写文件，不要直接读写，否则以后在远程机器上不能用。
- C++ 出错会使整个窗口崩溃，agent 不受影响。见下文“出错时”。

## 怎样打开

- 工具栏右边的 `⋯`，或 Ctrl+Shift+P：列出全部 mod，在当前工作区中打开。最近使用的有自己的按钮，再按一次关闭。它能做的事已经有另一个 mod 在做时，会换成它，不会打开两个。
- 新建菜单（Ctrl+Shift+N）的“更多…”：列出同样的 mod，以选中的为主体新建工作区。常用的可以直接显示在菜单中：在 `~/.config/cerdr/settings.json` 的 `newMenu` 中加一项 `{ "title": "PDF", "mod": "pdf-reader" }`。
- 快捷键：在 `~/.config/cerdr/triggers.json` 中加一条规则，例如 `{ "on": "key:ctrl+shift+y", "call": "pdf.view", "input": { "file": "/path/a.pdf" } }`。

## Panel

| 成员 | 说明 |
|---|---|
| `input` | 打开时传入的内容，总是一个对象。创建时已经就绪；再次打开时变化，用 `onInputChanged` 处理 |
| `title` | 显示在列表等处的名称，例如文件名。不设置时使用 mod 的名称 |
| `icon` | 显示在标题栏上、标题前面的图标，例如文件的类型或者 agent 的头像。不设置时没有。路径从 `mod.json` 所在的目录算起。它与 `mod.json` 中的 `icon` 不同：那个代表整个 mod，用在工具栏和菜单里 |
| `file` | 面板里打开的文件的绝对路径，没有时为空。设置以后，标题栏上有复制完整路径和打开所在位置的按钮，不需要自己做 |
| `shortcuts` | 现在能用的快捷键，用户按 Ctrl+F1 时列出，例如 `shortcuts: [{ keys: "F12", text: qsTr("转到定义") }, { keys: ["PgUp", "PgDown"], text: qsTr("翻页") }]`。只用来显示，按键仍由你自己处理。按键写作 `Ctrl+Shift+C`、`Alt+Left`、`Ctrl+Click` 这样，箭头和“点击”会换成好看的写法。随状态变化时写成绑定，用不了的不要列 |
| `pick(一组)` | 从数组中固定选一项，例如 `icon: pick(options.faces) \|\| ""`。同一个面板总是选同一个位置上的，重启以后也是；数组为空时没有结果。不同的面板可能选到相同的。列表等处可以对其中的面板使用同名的方法 |
| `options` | 选项现在的值，见上文“选项” |
| `background` | 整个面板的底色，由 cerdr 画，不设置时是 `Cerdr.theme.background`。不要自己画一个铺满的矩形：底色可能是透明的，叠两层会不一样，也会盖住 layout 的背景图片 |
| `workspace` | 所属的工作区。`scope` 为 `window` 时为空，应使用 `Cerdr.workspaces.current` |
| `focusItem` | 得到键盘焦点时由哪个元素接收输入。不设置表示不需要键盘，点击后焦点回到原处。用户打开面板时 cerdr 会把键盘交给它，载入内容以后不要自己再调用 `forceActiveFocus()`：agent 打开的或者重新加载时，用户可能正在终端里输入 |
| `dirty` | 现在关闭会丢失内容时设为 `true`，用户关闭或换用别的 mod 之前会先确认。没有内容会丢失时应为 `false`，否则每次关闭都要多回答一次 |
| `dirtyReason` | 会丢失什么，显示在确认的对话框里，例如“有 2 条意见还没有提交”。不写时显示通用的文字 |
| `status` | 正在做什么，显示在列表和标签上，例如 `status: ({ state: "working", text: "正在测试", progress: 40 })`。`state` 是 `idle`、`working`、`blocked`（等用户处理）、`done`（用户看到以后自动变为 `idle`）、`error`、`interrupted`、`notice` 或 `ended`；需要用户处理的算进 `Cerdr.workspaces.waiting`。`kind`、`text`、`progress`（0 到 100）和 `since` 可以不写。显示终端的 mod 写 `status: terminal ? terminal.status : ({})`；从来没有写过 `status` 时，默认是面板中的终端（`input.term`）的状态，没有终端时为空。窗口关闭后 mod 不运行，也就没有状态 |
| `function` | 正在做哪个功能，例如 `"file.preview"`；用户直接打开 mod 时为空。提供几个功能的 mod 用它区分，写作 `root.function`。再次打开时可能变化，这时在 `onRequestsChanged` 中读取，它已经是新的 |
| `requests` | 第几次被要求打开。再次打开时加一，即使 `input` 没有变化，因此要在每次打开时做些什么的，写在 `onRequestsChanged` 中。重新打开窗口时不变：把处理过的记在 `savedState` 中，就能知道有没有还没处理的，例如窗口关着时 agent 要求打开的 |
| `keepOpen` | 设为 `true` 时，`complete()`、`fail()` 或者取消调用以后面板留着。面板里还有别的内容时使用，例如用户自己打开的文件 |
| `savedState` | 可以保存为 JSON 的状态，重新打开窗口或 mod 更新后交还。修改时要整个重新赋值，例如 `savedState = { text: "…" }`。用户换用别的 mod 再换回来时也会交还；不会收到别的 mod 保存的内容 |
| `close()` | 关闭面板。有人在等结果时，对方得到“已取消” |
| `openAbove(功能, 输入)` | 与 `Cerdr.call` 相同，但是打开的临时界面盖在这一个的上面，关掉以后回到这里，例如从设置里打开 layout 列表。只用于 `scope` 为 `window` 的临时界面；用 `Cerdr.call` 时，新打开的代替现在的 |
| `call` | agent 或脚本在等结果时，是这次调用的编号，否则为空。面板已经打开时可能接到新的调用，内容也许已经变化，在 `onCallChanged` 中重新读取 |
| `complete(结果)` | 工作完成，按功能定义的 `output` 填写结果；面板随之关闭 |
| `fail(原因)` | 无法完成，把原因告诉等待的一方。没有人在等时不起作用 |
| `exec({ argv, cwd, timeout }, r => …)` | 在工作区所在的机器上运行命令。`cwd` 默认为工作区的目录，`timeout` 默认 30000 毫秒。结束后 `r` 中有 `code`、`out`、`err`、`truncated`（输出超过 4 MB）；没有运行成功时 `r.error` 是原因。面板关闭后不再回调 |
| `readFile(path, r => …)` | 读取工作区所在的机器上的文本文件，`path` 是绝对路径。`r` 中有 `text`、`version`（内容的版本，保存时交回）和 `writable`。不能读取时 `r.error` 是原因，`r.code` 是种类：`no_file`（没有）、`not_text`（不是 UTF-8 的文字）、`too_big`（超过 5 MB）或 `failed` |
| `fileUrl(path)` | 工作区所在的机器上的一个文件的网址，用作 `Image` 的 `source`，或者交给 `WebPage` 中的网页。目录以 `/` 结尾，其中的文件可以写相对的路径。不要自己拼 `file://`，否则以后在远程机器上不能用；现在不能显示时为空 |
| `writeFile({ path, text, version }, r => …)` | 保存。`version` 是读取或上次保存时得到的，新建文件时不写。成功后 `r.version` 是新的版本。这期间别人改过时不写入，`r.code` 是 `changed`，文件已经不在时是 `gone`：先告诉用户，要覆盖时重新读取，再用得到的版本保存 |
| `removeFile({ path, version }, r => …)` | 删除，其余与 `writeFile` 相同。本来就没有这个文件时不写 `version`，也算成功。在 `ownFolder` 中时，因此空了的目录一起删除 |
| `ownFolder(r => …)` | 这个 mod 存放自己的文件的目录 `r.folder`，在 cerdr 的数据目录里，不在用户的项目里面，例如自带的笔记。每个 worktree 一个（不在 git 仓库中的，每个目录一个），卸载 mod 或者删除 worktree 以后还在。它可能还不存在，`writeFile` 会建立。`workspace.folder` 变化时，例如用户在终端里进入了别的目录，要重新取得 |
| `pasteImage(folder, r => …)` | 剪贴板里是图片时存到 `folder` 中，没有这个目录时建立，返回 `true`；`r.paths` 是存成的文件，文件名按时间取，不覆盖。不是图片时什么也不做，返回 `false`，这时照常粘贴文字。截图、网页上的图片和文件管理器里复制的图片文件都可以，复制的文件可能有几个，原来的不动。`Cerdr.clipboardImage` 说明剪贴板里现在是不是图片 |
| `leaving()` | 信号：就要关闭，或者窗口就要退出。可以最后保存一次，但收不到结果。平时就自动保存的 mod 使用它，不用询问用户；会丢失内容、要先询问的用 `dirty` |
| `watchedFiles` | 要留意的文件（绝对路径的数组，不限于文本文件）。面板看得见时，其中的文件有变化就发出信号 `fileChanged(path)`，最多晚一秒；看不见时不查看，再看见时补上。刚开始留意时每个文件也通知一次。收到后重新读取，再比较 `version`：可能是自己保存的，也可能已经改回来了 |
| `startLanguage(path, r => …)` | 为一个文件启动语言服务器，由语言支持决定用哪个。`r.server` 是编号，`r.root` 是项目的目录，没有时为空。同一个项目的同一种语言只启动一份，编号相同。`r.code` 是 `not_installed`（没有安装）、`not_built`（项目还没有编译过）时不能启动。面板关闭时自动结束 |
| `tellLanguage(server, message)`、`stopLanguage(server)` | 发送一条消息（LSP 的 JSON，前面的长度由 cerdr 加上）；结束它。它发来的消息由信号 `languageSaid(server, messages)` 交来，按次序，每条是一段 JSON；自己结束时有信号 `languageEnded(server, reason)`，`reason` 为空表示与它断开了，可以再次启动 |
| `restart()` | 重新运行面板中已结束的终端 |

## Cerdr

| 成员 | 说明 |
|---|---|
| `Cerdr.workspaces` | 所有工作区，可以直接作为模型，每项的 `workspace` 是一个 `Workspace` |
| `.current`、`.order`、`.waiting`、`.count` | 当前的；按显示顺序排列的（同一项目的排在一起，不随状态变化）；等待用户处理的，最紧急、等得最久的在前；数量 |
| `.selectNext(1)`、`.selectWaiting()` | 切换到下一个、下一个等待处理的。切换到某一个用它自己的 `select()` |
| `.create({folder, command, name}, r => …)` | 新建。`command` 为空时打开 shell；写 `mod` 时以它为主体，没有终端 |
| `Cerdr.agents` | 全部工作区里的 agent，可以作为模型，每项的 `agent` 是一个 `Agent`；`.items`、`.count`。已经按显示的顺序排列：等你处理、已完成、工作中、空闲 |
| `Cerdr.terminals` | 所有终端，可以作为模型，每项的 `terminal` 是一个 `Terminal`；`.find(address)` |
| `Cerdr.call(功能, 输入)` | 使用一个功能，由 cerdr 选择 mod 并打开面板 |
| `Cerdr.mods` | 用户能打开的全部 mod，每项有 `id`、`title`、`description`（可能为空）、`icon`、`multiple`、`scope` |
| `Cerdr.toolbar` | 工具栏上的按钮，每项有 `mod`、`function`、`title`、`icon`、`multiple` |
| `Cerdr.functions` | 全部功能，例如 `Cerdr.functions["diff.view"]`，其中有 `title`、`providers`（能提供它的 mod，下次会使用的在前）和 `pinned`（固定使用的，没有时为空） |
| `Cerdr.shortcuts` | 功能对应的快捷键，用来显示，例如 `Cerdr.shortcuts["workspace.new"]` 为 `Ctrl+Shift+N`；没有时为空 |
| `Cerdr.layout` | 正在使用的 layout：`id` 是名称，安全模式下为空；`adjusted` 表示用户调整过面板的摆放，可以用 `Cerdr.call("layout.restore")` 恢复，用 `Cerdr.call("layout.save", { name })` 另存；`options` 是它的参数，每项有 `id`、`value`（现在的）和 `texts`（`values` 怎样显示），其余的与 layout 文件中的相同，用 `Cerdr.call("layout.set", { name: id, value })` 改变，用 `Cerdr.call("layout.reset")` 全部恢复默认；`foldSide` 是工作区列表所在的一列在窗口的哪一边，`left` 或 `right`，不能收起时为空，`folded` 表示已经收起，用 `Cerdr.call("layout.fold")` 收起或展开 |
| `Cerdr.layouts` | 可以选用的全部 layout，每项有 `id`、`title`、`current`（正在使用）、`problem`（不能使用的原因，能用时为空）和 `missing`（用到但没有安装的 mod，每项有 `mod` 和 `from`）。用 `Cerdr.call("layout.use", { name: id })` 切换，用 `Cerdr.call("layout.install", { name: id })` 请用户决定要不要安装缺少的 |
| `Cerdr.open(mod)` | 在当前工作区中打开。只能打开一个的，已经打开时转到它；它能做的事已经有另一个 mod 在做时，换成它 |
| `Cerdr.toggle(mod, 功能)` | 与按下工具栏按钮相同：没有显示时打开，已经显示时关闭 |
| `Cerdr.panelFor(mod)` | `open` 会转到或者换掉的面板，为空时会新打开一个 |
| `Cerdr.trigger(on, 值)` | 按触发规则处理一次点击：`("click.path", { path, line })`（文件）、`("click.folder", { path })`（目录）或 `("click.url", { url })` |
| `Cerdr.notify(文字)` | 在窗口底部显示提示 |
| `Cerdr.compare(原来的文字, 现在的文字)` | 按行比较，结果与 `git diff` 中 `@@` 开头的各段格式相同，相同时为空 |
| `Cerdr.clipboardImage` | 剪贴板里是不是图片，是图片时粘贴应当用面板的 `pasteImage` |
| `Cerdr.language(路径)` | 处理这个文件的语言支持，各项与“语言支持”中的相同，没有时为 `null`。启动它用面板的 `startLanguage` |
| `Cerdr.fonts(只要等宽的)` | 这台电脑安装的字体的名称，参数可以不写 |
| `Cerdr.shortPath(路径)` | 用来显示的路径，用户目录写成 `~` |
| `Cerdr.theme` | 现在的主题。颜色 `background`、`canvas`（面板后面的）、`sidebar`、`popup`（菜单等盖在别的内容上面的，不透明）、`input`、`raised`、`hover`、`selected`、`border`、`accent`、`accentBackground`、`text`、`textStrong`、`textDim`、`textNote`、`icon`、`working`、`waiting`、`done`、`error`、`noticeBackground`、`warningBackground`、`addedBackground`、`removedBackground`、`scrollbar`，终端的 `terminalBackground`、`terminalText`、`terminalSelection`；`dark`（背景是深色的，需要自己选择颜色时使用）；`terminalFont`、`terminalFontSize`（点）；`fontSize`、`smallFontSize`（像素）；`gap`、`radius`（面板之间的距离和圆角，像素，由 cerdr 处理，mod 通常不需要）。用户随时可能换主题，写成绑定就会跟着变化 |
| `Cerdr.settings` | 用户的 `settings.json`，见下文 |
| `Cerdr.interfaceLanguages` | 界面可以使用的语言，每项有 `id`（写进 `language` 的）和 `name`（用这种语言自己的文字写） |
| `Cerdr.changeSetting(名称, 值)` | 用户在界面上选择以后，写进 `settings.json`，立即生效，其中的注释不变。值为 `null` 时去掉这一项，即恢复默认。只能改 `language`、`focus` 和 `sounds`，不能修改时在窗口底部说明 |
| `Cerdr.worktrees` | git worktree。`look(目录, r => …)` 查看一个目录，`r` 中有 `repo`（不在 git 仓库中时为空）、`branch`、`project`、`changes`（还没有提交的改动有几处）。`list(目录, r => …)`：所在项目的全部 worktree，`r` 中有 `project` 和 `worktrees`，每一项有 `path`、`branch`、`by`（由谁新建：`cerdr`、`claude`，不知道时为空）、`changes` 和 `commits`（还没有提交的改动，以及在别处找不到的提交，各有几个）、`users`（正在使用它的程序）、`removable`（可以删除）、`suggested`（删除后不会丢失内容）等。`remove(其中的几个, r => …)` 删除它们，有些没有删除时 `r.note` 说明原因；还没有提交的改动会丢失，要先让用户看到并同意。新建用 `Cerdr.workspaces.create({ folder: 目录, worktree: { branch: "" } }, …)`，分支名为空时自动取名 |
| `Cerdr.guide` | 供 agent 阅读的说明，用来代替自带的询问界面：`agent`、`file`、`functions`、`installed`、`edited`、`answer(选择, r => …)` |
| `Cerdr.styles` | 正在使用的 layout 中各个 mod 的样式，用来代替自带的列表。`mods`：能调整的，第一项总是公用控件（`id` 是 `controls`，没有图标），每项有 `id`、`title`、`icon`、`from`（现在的写在哪里：`layout`、`user`、`settings`，原样时为空）和 `earlier`（以前用过的，每项有 `version`、`icon`）；`unused`：layout 写了样式但没有安装的。`generate([mod…], r => …)` 请 AI 生成，做过样式的 agent 空闲时交给它，否则打开终端，会使用用户的额度，只在用户点击时调用；`adjust(mod, r => …)` 按要求修改；`reset(mod, r => …)` 恢复原样；`use(mod, version, r => …)` 换回以前的 |
| `Cerdr.confirm` | agent 写入文件之前是否先请用户确认，也由自带的询问界面使用：`agent`、`available`、`on`、`set(on, r => …)`。要在用户同意后才能开启 |

- **回调**：需要等待的操作都用同样的写法 `r => …`。`r.error` 为空表示成功，否则是原因，这时 `r.code` 是错误的种类；成功时 `r` 中是结果。
- `Workspace`：`id`、`name`（用户起的名字，可能为空）、`label`（用来显示的：用户起的、分支名或者目录名，同一个项目中不会重复）、`projectLabel`（所属项目的名字）、`fullLabel`（项目加上 `label`，用在没有写明项目的地方）、`folder`、`branch`、`project`（git 仓库的目录，各个 worktree 都算主仓库；不在仓库中时与 `folder` 相同）、`machine`、`openMods`（用户打开的 mod）、`adjusted`（用户调整过其中面板的摆放）、`panels.items`（打开的面板，每项有 `title`、`icon`、`file`、`shortcuts`、`function`、`mod`、`input`、`status`、`urgency`，`active`：用户正在使用的那个，`confirms`：正在代替 agent 询问，不是用户打开的，以及 `hidden`：在标签页的后面，或者被放大的面板挡住）、`status`（其中最需要处理的面板的状态，都不需要时是正在运行的那个）、`urgency`（大于 0 表示需要处理）、`asks`（agent 请用户做的事，例如“审阅代码改动”，没有时为空）、`agents`（其中的 agent，次序固定）、`terminals`、`terminal`（其中最需要处理的，可能为空）。方法：`select()` 切换到它，`close()` 关闭（需要时先请用户确认），`rename(名字)`。
- 其中的面板有四个方法：`show()` 显示它并转到它，例如它在标签页的后面时；`close()` 关闭，需要时先请用户确认；`use(mod)` 换用另一个 mod；`pick(一组)` 与 `Panel` 的相同，从数组中固定选一项。
- `Agent`：报告自己在做什么的面板，即其中的程序会报告状态的终端，或者设置了 `status` 的没有终端的 mod。`panel`（所在的面板，名字是 `panel.title`）、`workspace`、`terminal`（不在终端里的为空）、`asking`（它请用户处理、正在等结果的面板，例如审阅，没有时为空）、`status`（在等 `asking` 的结果时，是等你处理）、`group`（列表中属于哪一组：`waiting`、`done`、`working`、`idle`）、`model`（使用的模型，例如“Opus 5.6”，不知道时为空）、`effort`（思考强度，例如“medium”，不知道时为空）、`contextUsed`（上下文里有多少 token，不知道时为 -1）。方法：`select()` 转到它，在等 `asking` 的结果时显示那个面板。
- 面板、工作区、终端和 agent 的 `status` 格式相同：`state`（`interrupted` 重启前没有做完，`notice` 有还没看到的通知，`ended` 其中的程序已经结束，`unusable` 没有能用的 mod，只由 cerdr 设置；没有状态时为空）、`kind`（`blocked` 时在等什么：`permission`、`question`、`auth` 或空）、`text`、`progress`（没有时为 -1）、`since`（与 `Date.now()` 相同）、`urgency`。显示状态时用它，不必区分其中是终端还是别的 mod。
- `Terminal`：`address`、`label`（用来显示的名字）、`name`（用户起的）、`title`（其中的程序设置的）、`command`、`cwd`、`branch`、`project`、`repo`（工作目录的根）、`status`、`agent`（其中的程序会报告自己的状态，也就是 agent）、`running`（前台有程序在运行，停在命令提示符时为 `false`）、`program`（它的名称）、`ended`、`exitCode`。方法：`close()`、`rename(名字)`、`paste(文字)`（与用户粘贴相同，不会按回车）。
- `TerminalView`：显示一个终端的元素，设置 `term` 为终端的地址。`background` 是现在的底色，可能是透明的，通常交给面板的 `background`，这时把 `filled` 设为 `false`，自己不再画。鼠标移到网址或文件路径上时显示下划线，单独按住 Ctrl 0.3 秒后全部显示，只包括按触发规则现在有 mod 能打开的，不包括目录；按住 Ctrl 时变成小手，点击后发出 `linkActivated(on, values)`，可以直接交给 `Cerdr.trigger`。`scrollPosition` 和 `scrollSize`（都是 0 到 1）是现在显示的是历史输出的哪一部分，`scrollTo(position)` 滚动到那里，例如用来画滚动条。

## 用户的设置

`~/.config/cerdr/settings.json`，可以写注释，保存后立即生效。`layout`、`language`、`focus` 和 `sounds` 也可以在 `⋯` 菜单的“设置…”中选择。没有写的用默认值：

| 字段 | 说明 |
|---|---|
| `layout` | 使用哪个 layout，默认 `main`。按 Ctrl+Shift+L 选择时写在这里 |
| `language` | 界面的语言，例如 `en`、`zh`。没有写时跟随系统。重新打开窗口后生效，见“翻译” |
| `newMenu` | 新建菜单中的各项，每项有 `title`，以及 `command`（在终端里运行）或 `mod`（以它为主体），还可以写 `input` |
| `worktreeFolder` | 在哪里新建 git worktree，默认 `~/.local/share/cerdr/worktrees` |
| `theme` | 使用哪个主题，见下文。layout 中也能写，用户的设置优先 |
| `styles` | 各个 mod 的图标、选项和部件，用于所有的 layout，见下文 |
| `sounds` | agent 做完（`done`）、等用户处理（`blocked`）、出错（`error`）和普通的通知（`notice`）时的声音。每一项是声音文件、`true`（自带的）或 `false`（不播放）；`"sounds": false` 全部关闭。layout 中也能写，用户的设置优先 |
| `focus` | 键盘给哪个面板：`"click"`（默认）是单击的，`"hover"` 是鼠标所在的，鼠标从一个面板移到另一个时就换 |

### 主题

自带 `dark`（默认）、`light` 和 `night`（深蓝加金色）。用法：

```json
{ "theme": "light" }
```

```json
{ "theme": { "base": "light", "accent": "#b5531f", "terminalFont": "JetBrains Mono", "terminalFontSize": 12 } }
```

- 写成对象时，`base` 是以哪个主题为准，其余的是改动。没有 `base` 时，在 layout 的主题上改动；layout 也没有时是 `dark`。
- 自己的主题放在 `~/.config/cerdr/themes/<名称>.json`，保存后立即生效。只写 `background`、`text` 和 `accent` 三种颜色就可以，其余的由它们推算；全部字段见 `build/share/cerdr/themes/dark.json`。与自带的同名时使用自己的，因此也可以复制 `dark.json` 来修改。
- 颜色写作 `#rrggbb` 或者带透明度的 `#rrggbbaa`。`terminalColors` 是终端中的程序使用的 16 种颜色。
- 字体：`terminalFont`（终端和编辑器，默认 `monospace`）、`terminalFontSize`（点，默认 11）、`fontSize`（界面，像素，默认 14，从 10 到 18）。
- `gap` 是面板之间以及与窗口边缘的距离，`radius` 是面板的圆角，单位是像素，默认都是 0，最大 40。间距中露出 `canvas`。颜色 `background` 透明时面板和终端是透明的，露出 layout 的背景图片；编辑器和菜单总是不透明。
- 改得看不清时，用 `cerdr --safe` 打开，这时只用自带的 `dark`。
- 终端里的程序自己指定的颜色不变。Claude Code 用 `/theme` 选“Auto (match terminal)”时，按终端的背景选择深色或浅色。

## layout

layout 决定面板怎样摆放、什么样子，例子见自带的 [main.json](../layouts/main.json) 和 [night](../examples/layouts/night)。放进 `~/.config/cerdr/layouts/`，可以是 `<名称>.json`，或者文件夹 `<名称>/layout.json`，图片、声音、图标和效果放在其中，路径从 `layout.json` 所在的地方算起。正在使用的 layout 保存后立即生效，已经打开的面板跟着移动。

| 字段 | 说明 |
|---|---|
| `cerdr` | 按哪一版接口编写，见下文“接口的版本” |
| `title` | 列表中显示的名称，不写时用文件名 |
| `window` | 整个窗口共用的面板怎样摆放，例如左边的列表和工具栏，见下面的“摆放” |
| `workspace` | 工作区里的面板怎样摆放 |
| `toolbar` | 工具栏上固定的按钮，每项写 `function` 或 `mod`，还可以写 `icon` |
| `panel` | 每个面板上的标题栏和效果，见下文“效果” |
| `theme`、`sounds`、`styles` | 主题和声音，写法与用户的设置相同；各个 mod 的图标、选项和部件 |
| `mods` | 用到的 mod 从哪里取得 |
| `options` | 使用者可以选的参数，见下文“参数” |

都可以不写，这时与自带的 `main` 相同。

### 摆放

`window` 和 `workspace` 是一棵切分树：`row` 中的各项左右排列，`column` 中的上下排列，其中的每一项可以是一个位置，也可以再分：

```json
"workspace": {
  "row": [
    { "column": [{ "function": "terminal.open", "open": true }, { "function": "text.edit" }] },
    { "function": "diff.view", "size": 760 },
    { "other": true }
  ]
}
```

| 字段 | 说明 |
|---|---|
| `function`、`mod` | 这个位置显示哪个功能，或者哪个 mod。尽量写功能，这样用户安装的 mod 也用得上 |
| `content` | 只用于 `window`，必须有一处写 `true`：工作区显示在这里 |
| `other` | `true` 是没有提到的 mod 的位置。也可以写 `"left"`、`"main"`、`"right"`、`"top"` 或 `"bottom"`，只放 `area` 是它的。没有写时放在最右边，因此任何 mod 总能打开 |
| `size` | 在所在那一层的方向上的大小：大于 1 是像素，否则是比例。没有写的平分其余的空间，其中的第一个是主体，键盘焦点在这里 |
| `open` | 新建工作区时就打开；写数字时打开几个 |
| `input` | 打开时的输入 |
| `together` | 同一个位置有几个面板时怎样排列：`"row"`、`"column"` 或 `"tabs"`。没有写时，按地方够不够决定 |
| `line` | `false` 去掉与后一项之间的线 |
| `image`、`fit` | 面板后面的图片，见下文“背景图片” |

- 没有打开面板的位置不占地方。用户拖动过的以用户的为准，layout 文件不会改变。
- 自己写 `window` 时，工作区列表默认在每个工作区下面列出其中的 agent。要像自带的那样分成两个列表，加上 `agent.list`，并让工作区列表不再列出：

```json
"window": {
  "row": [
    { "column": [{ "function": "workspace.list", "input": { "agents": false } }, { "function": "agent.list" }], "size": 250 },
    { "column": [{ "function": "mod.bar", "size": 34 }, { "content": true }] }
  ]
}
```

- 用户可以收起工作区列表所在的一列（Ctrl+Shift+B），layout 不用另外写什么：列表在旁边单独的一列里就可以。这时只有 48 像素宽，自带的列表显示编号、状态和 layout 给它写的图片。自己写的列表宽度不到 64 像素时，也应当换成只有图标或编号的样子。
- layout 不带 mod。用到不是自带的 mod 时，在 `mods` 中写明从哪里取得，没有安装的用户第一次使用时会看到，可以选择安装哪几个：

```json
"mods": {
  "usage-chart": "https://github.com/someone/usage-chart",
  "notes": "https://github.com/someone/my-mods#mods/notes"
}
```

地址是 git 仓库，可以是 `https://`、`ssh://`、`git@` 或本机的目录；`#` 后面是仓库中的子目录，一个仓库可以放几个 mod。其中应当有 `mod.json`，`id` 与这里的名称相同。

### 参数

一个 layout 可以是一整套：列出几个参数，使用者在 layout 列表（Ctrl+Shift+L）里按“调整…”来选，layout 按它们决定样子，改了立即生效。风格相同的用参数，风格不同的另写一个 layout。

```json
{
  "title": "我的",
  "options": {
    "time": { "type": "string", "values": ["黑夜", "白天"], "default": "黑夜", "description": "背景" },
    "agents": { "type": "bool", "default": true, "description": "agent 单独列成一个表" },
    "size": { "type": "int", "default": 14, "min": 10, "max": 18, "description": "字号" }
  },
  "theme": { "base": { "$time": { "黑夜": "night", "白天": "light" } }, "fontSize": "$size" },
  "window": {
    "row": [
      { "column": [
          { "function": "workspace.list", "input": { "agents": { "$agents": { "true": false, "false": true } } } },
          { "$agents": { "true": { "function": "agent.list" } } }
        ], "size": 250 },
      { "column": [{ "function": "mod.bar", "size": 34 }, { "content": true }] }
    ]
  }
}
```

- `options` 中每一项都要有 `type`、`default` 和 `description`，后者是界面上显示的名称，要短。次序与文件中的相同。
- 例如 `"$size"` 换成参数 `size` 的值，可以写在 `options` 和 `title` 以外的任何地方。
- `{ "$名称": { 值: 内容 } }` 按参数的值选用一段，只用于 `bool` 和写了 `values` 的 `string`。内容可以是任何东西，里面还可以再选；没有写的值，就没有这一项。不能与别的字段写在同一个对象里，要分别选几个字段时，把各个字段的值写成这样，或者选用整个对象。
- 没有比较、计算和“并且、或者”。cerdr 检查全部组合，最多 256 种，有一种不能用时，列表中说明是哪一种。

| `type` | 怎样选 | 另外要写的 |
|---|---|---|
| `bool` | 开关 | |
| `string` | 几选一 | `values`，也就是给人看的文字，译文放在 `i18n` 中 |
| `int`、`number` | 滑杆，也可以直接写数字 | `min` 和 `max` |
| `color` | 颜色，写作 `#rrggbb` 或 `#rrggbbaa` | |
| `font` | 这台电脑安装的字体 | `"fixed": true` 时只列出等宽的，用于终端 |

用户选的写在 `~/.config/cerdr/styles/<layout>/options.json`，例如 `{ "time": "白天" }`，也可以直接修改。用一条触发规则可以改变一个参数，不写 `value` 时换成下一个：

```json
{ "on": "key:ctrl+shift+b", "call": "layout.set", "input": { "name": "time" } }
```

### 图标、选项和部件

给用到的 mod 换图标，填写它们的选项，改变其中的部件。名称是 mod 的 `id`，能填哪些看它的 `mod.json`；`controls` 是公用控件，用于所有的 mod：

```json
"styles": {
  "workspaces": { "options": { "mark": "bar" }, "parts": { "row": { "height": 40 } } },
  "review": { "icon": "review.svg", "parts": { "button": { "radius": 14 } } },
  "controls": {
    "parts": {
      "button": { "radius": 0, "border": "accent", "hover": { "fill": "accent", "text": "background" } },
      "popup": { "image": "frame.png", "edges": 12 }
    }
  }
}
```

- 公用控件有 `button`、`primaryButton`（最主要的按钮，除了颜色都与 `button` 相同）、`iconButton`（工具栏和标题栏上的图标按钮，圆角、字体、鼠标经过和选中时与 `button` 相同）、`tab`（标签页，与 `iconButton` 相同）、`bar`（工具栏、标题栏等横条）、`input`、`check`、`popup`、`menu`（右键菜单，与 `popup` 相同）、`noticeBar`（内容上方的一条说明）和 `item`（列表和菜单中的一项）。写在某个 mod 的 `parts` 中时只用于它里面的，先于 `controls` 中的。
- 部件能写的内容：

| 名称 | 说明 |
|---|---|
| `fill`、`fillTo`、`across` | 底色；渐变到的颜色，从上到下；改为从左到右 |
| `border`、`borderWidth`、`sides` | 边框的颜色和粗细（0–8）；只画哪几边，例如 `["bottom"]`，这时没有圆角 |
| `radius` | 圆角 |
| `image`、`edges`、`tile` | 画在底色上面的图片，拉伸到占满；四边不拉伸的宽度，用来做花纹边框；中间重复而不是拉伸 |
| `shadow`、`shadowSize`、`shadowOffset` | 阴影的颜色；向外变淡的距离，0 时边缘清楚；向右下移动的距离 |
| `height`、`padding`、`spacing` | 高度；左右的空白；与下一项的距离 |
| `text`、`detail` | 主要和次要文字的颜色 |
| `font`、`fontSize`、`weight`、`letterSpacing` | 字体；主要文字的大小，其它的跟着变；粗细（100–600）；字间距 |
| `hover`、`selected` | 鼠标经过和选中时的样子，其中能写 `fill`、`fillTo`、`border`、`borderWidth`、`image`、`text`、`detail`。没有写 `hover` 时在写明的底色上变亮一点，没有写 `selected` 时仍然看得出选中了哪个 |

- 颜色写 `#rrggbb` 或者带透明度的 `#rrggbbaa`，也可以写主题中颜色的名称，例如 `accent`，这样换主题时跟着变。
- 图标和类型是 `path` 的选项写文件的路径，从 `layout.json` 所在的地方算起；`path[]` 是几个文件的数组。图标建议用 SVG，颜色写作 `currentColor`。
- 头像的大小随标题栏变化，默认只有 18 像素。要看得清，把公用控件的 `bar` 加高，例如 `"height": 40`。
- mod 没有安装时先留着，装上以后生效。写错的在窗口底部说明，改用 mod 自己的。
- 自带的 mod 有这些选项和部件，说明见各自的 `mod.json`：

| mod | 选项 | 自己的部件 |
|---|---|---|
| `workspaces`（工作区列表） | `detail`、`branch`、`mark`；`projectPictures`、`projectSize`（项目的图片）；`resting`、`working`、`blocked`、`figureSize`（agent 的图片） | `header`（最上面收起和打开设置的一行）、`row`（一个工作区）、`agent`（工作区下面的一个 agent）、`group`（各组的标题）、`line`（从标题连到各个工作区的线，写了 `border` 才画）、`action`（最下面的两项） |
| `agents`（agent 列表） | `resting`、`working`、`blocked`、`figureSize`（agent 的图片） | `row`（一个 agent）、`group`（各组的标题） |
| `toolbar`（工具栏） | `location`、`iconSize` | 用公用控件的 `bar`、`iconButton` |
| `panel-bar`（标题栏） | `centered` | 用公用控件的 `bar`（`selected` 是正在使用的面板的）、`tab`、`iconButton` |
| `review`（审阅） | `files`（文件列表在左边还是上面） | `fileList`、`file`（其中的一项）、`fileRow`（文件的标题行）、`note`（写好的意见） |
| `terminal`（终端） | `agentIcons`（agent 的头像，一组图片，显示在标题栏上） | `notice`（程序结束以后的说明） |

列表里可以显示图片，默认没有。为某一个 mod 写了图片时，在 `window` 中也写明用它，例如 `{ "function": "workspace.list", "mod": "workspaces" }`：没有写明时，用户另外安装的列表优先，图片就没有用上。agent 的图片在工作和等用户处理时可以换成另外两组，三组的次序相同时，换来换去的是同一个人物；次序与 `agentIcons` 也相同时，标题栏上的也是同一个。用 GIF 或 WebP 时会动，平时停在第一帧。SVG 按它自己写的 `width` 和 `height` 画，不要小于显示的高度，否则会模糊。

```json
{
  "styles": {
    "workspaces": { "options": { "projectPictures": ["houses/palace.png", "houses/church.png"], "projectSize": 64 } },
    "agents": {
      "options": { "resting": ["people/warrior.gif", "people/scholar.gif"], "working": ["people/warrior-works.gif", "people/scholar-works.gif"], "figureSize": 96 }
    }
  }
}
```

用户也能填写，格式相同。写在 `settings.json` 的 `styles` 中时用于所有的 layout；只用于某一个 layout 时，写在 `~/.config/cerdr/styles/<layout>/<mod>/style.json`，内容只有这个 mod 的部分，图片放在旁边，删除这个文件夹就恢复：

```json
{ "icon": "review.svg", "options": {}, "parts": {} }
```

逐项决定，优先的次序是：`settings.json`，用户为这个 layout 写的，layout，`mod.json`。

也可以请 AI 来写：打开 `⋯` 菜单中的“设置…”，在“mod 的样式”后面按“调整…”。列表的第一项是公用控件，其它 mod 会照着它的样子，因此先做它。写完后运行 `cerdr styles` 检查，它列出各个 mod 现在用的样式和写错的地方，后面加上 layout 的名称可以检查没有在用的；`cerdr styles reset <mod>`（公用控件是 `controls`）把用户为这个 layout 写的收起来，以后能在同一个列表中换回去。

### 背景图片

写在切分树中，图片放在 layout 的文件夹里，这样换成别的内容后立即更新：

```json
"theme": { "gap": 8, "radius": 6, "background": "#0e1426c0" },
"workspace": {
  "row": [{ "function": "terminal.open", "open": true }, { "other": true, "size": 0.4, "image": "side.jpg" }],
  "image": "work.jpg", "fit": "cover"
}
```

- 写在 `window` 或 `workspace` 的最外层时，在整个窗口或者整个工作区的后面；写在某一个位置上时，只在那里的面板后面。
- `fit`：`cover`（默认，占满，多出的裁掉）、`contain`（完整显示）、`stretch`（拉伸）、`tile`（重复）。
- 面板的底色要透明才能看到图片，见上面的“主题”。

### 效果

只影响样子、画在每个面板上层的，例如运行时的动画，是 layout 的一部分，不是 mod：不需要安装，换了 layout 就没有了。写成一个 QML 文件，放在 layout 的文件夹里，例子见 [Glow.qml](../examples/layouts/night/Glow.qml)：

```json
"panel": [{ "function": "panel.bar" }, { "effect": "Glow.qml" }]
```

- 与 mod 一样，根元素是 `Panel`，可以使用 `Cerdr` 中的内容。`target` 是所在的面板，`target.status` 是它的状态，成员与上面的 `status` 相同；`target.active` 表示用户正在使用它，可以用来画出不同的边框。
- 大小与面板相同，包括标题栏。背景是透明的，不要画满，否则会挡住内容。
- 只用来看：鼠标和键盘都由下面的面板处理，这里的 `MouseArea`、`HoverHandler`、`focusItem` 不起作用。
- 需要调整的地方用 `options` 传给它：`{ "effect": "Glow.qml", "options": { "speed": "$speed" } }`，值是文字、数字、`true` 或 `false`，在其中用 `root.options.speed` 读取。改变时不重新加载。
- 每次重画都要重画整个窗口，动画只在需要时运行，`visible` 为 `false` 时停止。用 `Timer` 控制每秒重画的次数，20 次通常足够。

## 控件

`Cerdr` 中有几个常用的控件，样子与自带的 mod 一致。它们都是普通的 QML 元素，大小和位置照常设置。

| 控件 | 说明 |
|---|---|
| `TextButton` | 按钮：`text`、`primary`（最主要的那个，用强调色）、`chosen`（按回车就是按它，由 mod 处理按键）、`padding`，按下时发出 `clicked()`。`enabled: false` 时变淡 |
| `Part`、`PartText` | 有名字的部分和其中的文字，见上文“部件” |
| `ListRow` | 列表中的一项，鼠标经过和选中时变色：`selected`、`size`（样式没有写高度时使用，默认 34）、`mouseOver`。它是名称为 `item` 的 `Part`，其中的文字用 `PartText` |
| `IconButton` | 平时没有底色的图标按钮：`icon`、`label`（没有图标时显示的文字）、`iconSize`、`selected`（已经打开），`tint`（有特别含义的颜色，样式不改变它），`around`（所在横条的 `look`，图标跟着其中文字的颜色），`mouseOver`，按下时发出 `clicked()` |
| `CheckMark` | 勾选框的样子：`checked`；代表几项、只选了其中一部分时 `partial` 为 `true`；`enabled: false` 时变淡。点击和按键由 mod 处理 |
| `Icon` | 图标，填满自己的大小，默认 16×16：`source`、`color`（代替 SVG 中的 `currentColor`，默认是 `Cerdr.theme.icon`）、`relativeTo`（自己写控件时用：`source` 是相对的路径时，从这个元素写在哪个文件里算起）、`ready`（读到了图片）。其它图片照原样显示 |
| `ChoiceRow` | 几项里选一个，排成一行：`options`（每项有 `value` 和 `text`）、`value`（现在的）；用户选了另一个时发出 `chosen(value)`，由 mod 修改 `value` |
| `InputField` | 单行输入框：`text`、`hint`（没有内容时显示）、`line` 和 `lineWidth`（边框，默认没有）、`padding`、`selectAll()`，按回车时发出 `accepted()`。可以直接作为 `focusItem`；上下键、Tab 和 Esc 用 `Keys` 处理。`input` 是其中的 `TextInput` |
| `PopupBox` | 弹出的框：后面变暗，框在中间，写在里面的元素从上到下排列，高度随内容变化。`boxWidth`、`padding`、`verticalPadding`、`spacing`，`shade`（后面的颜色）；`inCorner: true` 时在右上角，后面不变暗，用于列表；点击时发出 `pressedInside()`（框里的空白处）或 `pressedOutside()`。后面的界面收不到鼠标，不用时设 `visible: false` |
| `PopupMenu` | 右键菜单和下拉列表，放在 mod 的最上层并充满它。右键菜单用 `open(元素, 位置, 各项)` 打开，位置相对于这个元素，每项有 `text` 和 `run`；下拉列表用 `openBelow(按钮, 各项)`，在按钮下面展开，每项另有 `checked`：是不是正在用的。放不下时可以滚动，比面板宽时显示到面板外面；选了一项、点击别处、按 Esc 或者转到别的面板时关闭 |
| `AgentRow` | agent 列表中的一项，`agent` 是要显示的。名字、在等什么和多久了，点击后转到它，✕ 关闭它所在的面板。`name` 是 mod 给它起的部件名；`placed` 写明在哪个工作区、使用的模型、思考强度和上下文用了多少（默认写明，放不下时省略思考强度）；`grouped` 上方的标题已经写明状态；`pictures` 前面的图片，直接写 mod 的 `options`，其中有 `resting`、`working`、`blocked`（各一组图片，见 `workspaces` 的 `mod.json`）和 `figureSize`（高度）；`lit` 所在的工作区正在显示，不需要变亮时设为 `false`。用户点右键时发出 `menuRequested(位置, 各项)`，交给 `PopupMenu`。宽度不到 64 像素时只显示图片或者所在工作区的编号，加上状态的圆点，这时用 `note` 指定的 `SideNote` 写明是哪一个 |
| `SideNote` | 很窄的列表旁边的说明，显示在面板外面，写在 mod 的最后。`below` 为 `true` 时显示在下面，例如横着的一排按钮。每一项有属性 `says`，内容是 `title`、`detail`、`state`、`color`（状态的颜色）和 `text`，都可以没有；鼠标移上去和离开时调用 `point(这一项, 在不在上面)`。`rename(这一项, 现在的名字, 做法)` 在那里改名，回车后用新的名字调用最后一个参数。`close()` 收起 |
| `ScrollMark` | 滚动条，说明现在看到哪一部分。`area` 是要滚动的 `Flickable` 或 `ListView`，写在它的旁边，不是里面。内容不够长时不显示 |
| `StateWords` | 不显示的元素，把 `status` 变成文字和颜色：`name`（例如“等你许可”）、`elapsed`（例如“2 分钟”，不需要时为空）、`color`（不需要处理也不在工作时是透明的） |
| `NameEdit` | 改名用的输入框，盖在原来的文字 `over` 上，平时隐藏。`open(现在的名字)` 打开，回车后发出 `renamed(名字)` |
| `WorktreeList` | 列出几个 worktree 供用户选择：`items`（`Cerdr.worktrees.list` 得到的 `worktrees`）、`chosen`（选中的，默认是删除后不会丢失内容的）、`detailed`（也显示路径和“打开”，点击时发出 `opened(worktree)`）、`maximumHeight`。按键用 `move(±1)` 和 `toggle(current)` 处理 |
| `NoticeBar` | 显示在内容上方的一条说明，文字为空时不占地方：`text`，`choices`（用户可以选择的做法，每项有 `text` 和 `action`，第一个是默认的，最后一个是什么也不做）。面板窄时按钮在文字下面；得到键盘焦点时用左右键和回车选择 |
| `WebPage` | 显示 mod 自己的一个网页，见下文 |

```qml
PopupBox {
    anchors.fill: parent
    spacing: 12
    onPressedOutside: root.close()
    InputField { id: name; width: parent.width; hint: "名称"; onAccepted: root.save(text) }
    TextButton { text: "保存"; primary: true; enabled: name.text !== ""; onClicked: root.save(name.text) }
}
```

```qml
Rectangle {
    id: row
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: at => menu.open(row, at.position, [{ text: "删除", run: () => root.remove() }])
    }
}
PopupMenu { id: menu; anchors.fill: parent }  // 写在最后，盖住其它内容
```

### 网页

QML 不方便做的，例如代码编辑器，可以写成网页，用 `WebPage` 显示，例子见 [editor](https://github.com/liwei-cpp/cerdr-mods/blob/main/mods/editor)。需要安装 Qt WebEngine 的 QML 模块。每个网页要占用几十到几百 MB 内存，因此第一次看见时才启动，看不见 5 分钟以后释放，再看时重新载入；网页的进程意外结束时窗口不受影响，也会重新载入。

```qml
WebPage {
    id: web
    anchors.fill: parent
    page: Qt.resolvedUrl("page.html")
    host: backend
    onRestarted: tell("show", root.text)  // 网页是空的，重新交给它内容
    Component.onCompleted: tell("show", root.text)
}
QtObject { id: backend; function chosen(line) { root.go(line) } }
```

```html
<script src="qrc:///qtwebchannel/qwebchannel.js"></script>
<script>
let host, cerdr
const page = { show(text) { document.body.textContent = text } }  // 由 tell 调用
new QWebChannel(qt.webChannelTransport, c => { ({ host, cerdr } = c.objects); cerdr.ready() })
</script>
```

- `tell(名称, 各个值)`：调用网页中 `page` 的函数。网页还没有准备好（`cerdr.ready()`）时先记下，之后依次执行。
- `host`：网页可以调用其中的函数，例如 `host.chosen(3)`。
- `ready`：网页准备好了；`broken`：意外结束超过 3 次，已经不再重新载入。
- 信号 `restarted()`：释放或者意外结束以后重新载入了；`failed(说明)`：网页用 `cerdr.failed(说明)` 报告的错误。
- `find()`：在网页中查找，右上角出现输入框，`endFind()` 关闭。网页中按 Ctrl+F 时可以调用 `cerdr.find()`。
- `keep`：为 `true` 时看不见也不释放，例如有没保存的内容；`releaseAfter`：看不见多少毫秒以后释放。
- `clipboard`：为 `true` 时网页中的脚本可以读写剪贴板。
- 只显示这一个网页，拖进来的文件和链接不能代替它；在新窗口打开的网址（`target="_blank"`）交给触发规则 `click.url`。
- `view`：其中 Qt 的 `WebEngineView`，还没有启动时为空。
- 主题是网页中的 CSS 变量，名称与 `Cerdr.theme` 相同，从一开始就有，换主题时随之变化：`color: var(--text)`、`font: var(--fontSize) var(--font)`、`var(--terminalFont)`、`var(--terminalFontSize)`；`--dark` 是 1 或 0。颜色写作 `#rrggbb` 或 `#rrggbbaa`。脚本需要知道换了主题时，用 `window` 的 `cerdrstyle` 事件。
- 只写了一部分内容的网页，没有画到的地方是 `background` 的颜色，总是不透明。

### 显示 Markdown

cerdr 提供显示 Markdown 的部分，包括表格、代码的颜色、流程图（`mermaid`）和本机的图片，网页中可以直接使用：

```html
<meta http-equiv="Content-Security-Policy" content="default-src file: qrc: data: 'unsafe-inline'; script-src file: qrc:">
<link rel="stylesheet" href="qrc:///cerdr/markdown.css">
<div id="reader" tabindex="-1" style="position: absolute; inset: 0; overflow: auto"></div>
<script src="qrc:///qtwebchannel/qwebchannel.js"></script>
<script src="qrc:///cerdr/markdown.js"></script>
<script src="page.js"></script>
```

```js
let host, cerdr
const view = new MarkdownView(document.getElementById("reader"),
    link => host.follow(link.url ?? "", link.path ?? "", link.line ?? 0), () => cerdr.find())
const page = { show(text, folder, base) { view.show(text, folder, base) } }
new QWebChannel(qt.webChannelTransport, c => { ({ host, cerdr } = c.objects); cerdr.ready() })
```

- `new MarkdownView(element, open, find)`：在 `element` 中显示，由它滚动。用户点击链接时调用 `open({ url })` 或者 `open({ path, line })`，文档里面的跳转不会调用；按 Ctrl+F 时调用 `find()`。
- `show(text, folder, base)`：显示一段文字。`folder` 是文档所在的目录，用来找链接；`base` 是它的网址（`fileUrl(folder + "/")`），用来找图片。内容变化时再调用一次，没有变的部分不重画，停在原来的地方。
- `topLine()`：最上面显示的是原文的第几行，可以是小数；`scrollTo(line, margin)`：使这一行在最上面，或者往下 `margin` 像素处。
- 文档可能是别人写的：其中的 HTML 不能运行脚本，网上的图片换成链接。网页也应像上面那样写明 `Content-Security-Policy`，不联网，自己的脚本写在单独的文件里。

## 翻译

用你习惯的语言写 mod，再为别的语言加上译文。没有译文时显示原文，不会出错。

- QML 和它的 JS 中，给人看的文字写成 `qsTr("…")`，变化的部分用 `.arg()` 填入，不要拼接，因为各种语言的次序不同：`qsTr("还有 %1 个").arg(n)`。
- 译文放在 mod 目录的 `i18n/en.json`，文件名是语言的编号：

```json
{ "还有 %1 个": "%1 left", "我的 mod": "My mod" }
```

- `mod.json` 中的 `title`、`description` 和选项的说明也查这个文件，不用另写。完整的例子见 [pdf-reader](https://github.com/liwei-cpp/cerdr-mods/blob/main/mods/pdf-reader)。
- `WebPage` 的网页里也有 `qsTr`，但是没有 `arg`，写成 `qsTr("找不到 %1").replace("%1", () => name)`。
- 全部 mod 的译文放在一起查找，自带的优先。你的译文要与自带的不同时，把 mod 的 `id` 写在第二个参数里，这时只查你自己的文件：`qsTr("打开", "my-mod")`。
- 查找时依次用：用户的语言，英文，原文。用户使用中文时不用英文的，直接显示原文；你的 mod 不是用中文写的，可以加上 `i18n/zh.json`。

登记给 Claude Code 的功能说明总是用原文，不用译文，因为用户同意的是它。准备给别人用的功能，原文建议用英文写，自己的语言写成译文。

功能和 layout 的名称同样翻译：放在 `functions/i18n/en.json`、`layouts/i18n/en.json`，layout 是文件夹时放在它自己的 `i18n` 目录里。

## 标题栏

工作区里有两个以上的面板时，每个上方都有标题栏，用来换用别的 mod、放大、拖动和关闭，因此 mod 自己不需要标题和关闭按钮，`title` 要能说明内容。只有一个面板时没有，能换用别的 mod 的除外。

提供 `panel.bar`、`scope` 为 `panel` 的 mod 代替自带的标题栏，每个面板各有一份，例子见 [panel-bar](../mods/panel-bar)。高度由根元素的 `implicitHeight` 决定。

- `target`（`Panel` 的成员）：标题栏所属的面板，有 `title`、`icon`（没有时为空，标题栏应当把它显示在标题前面）、`function`、`mod`、`asks`，`switchable`（可以换用别的 mod）、`active`（用户正在使用它），以及 `maximized`（可以修改，暂时占满整个工作区）。
- `target.file`：里面打开的文件，没有时为空。不为空时，标题栏应当有按钮调用 `target.copyFile()`（复制完整路径）和 `target.showFile()`（在文件管理器中显示它）。
- `target.tabs`：排成标签页时，是同一个位置的全部面板，包括 `target` 自己；没有时为空。标题栏负责把它们都列出来，用它们的 `show()` 切换、`close()` 关闭，否则用户看不到后面的面板。`urgency` 大于 0 的应当有标记。
- 用户抓住标题栏可以把面板拖到别处，由 cerdr 处理。标题栏上有几个标签页时，定义函数 `panelAt(x, y)`，返回这个位置的面板；没有定义时是 `target`。
- `target.use(mod)`：换用另一个 mod；`target.close()`：关闭。需要时先请用户确认。
- `Cerdr.pin(功能, mod)`：以后总用这个 mod，`mod` 为空时取消。

## 出错时

- 有错误时，窗口底部显示文件和行号，并继续使用上一个可用版本；从未成功过时改用下一个能提供该功能的 mod。
- JS 连续运行超过 2 秒会被中断，窗口底部说明是哪个 mod；一分钟内再次发生时停用它。耗时的工作放在 C++ 中，或者分成几次用 `Qt.callLater` 完成。
- 加载以后 10 秒内窗口意外退出，连续两次时停用它，窗口照常打开。
- 没有别的 mod 可以代替时，面板中说明原因。修改 mod 的任何一个文件就会重新加载；没有要修改的内容时，点击其中的“重新加载”。

## 给别人安装

把 mod 或 layout 的目录放进 git 仓库就可以，别人在“安装和更新”（从设置窗口打开）中填写仓库的地址，勾选要装的。

- 有 `mod.json` 或者 `layout.json` 的目录就是一个 mod 或 layout，在仓库的根上，或者往下最多三层，因此一个仓库里可以放几个。layout 的名称是目录名，在根上时是仓库的名称。
- 列表中显示 `title` 和 `description`，写清楚它能做什么。
- 只取得文件，不运行其中的任何内容，要编译或者下载的部分也要放进仓库。
- 发布一版就是打一个版本标签，例如 `git tag v0.1.0`，再用 `git push origin v0.1.0` 推送，不需要打包。别人默认安装数字最大的标签，也就是稳定版，有新的标签时才更新；想试用的可以选“最新”，跟着默认分支。没有版本标签的仓库，大家都跟着默认分支。标签写成 `v1.2.3` 或 `v1.2`，带后缀的（例如 `v1.0.0-beta`）不算。
- 比较的是它自己的目录：这个目录里的内容变了，别人检查更新时才会看到。
- 更新之前的一版会留着，可以换回来，因此新的一版也要能读取以前保存的内容，反过来最好也可以。

## 接口的版本

mod 和 layout 依靠的是这份说明中的内容：能写的字段、模块 `Cerdr`、控件、部件的样子和自带的功能。它们合称接口，有自己的版本，现在是 `1.0`，与 cerdr 的版本无关：

- 只增加内容时，后面的数字加一。为 `1.0` 写的，在 `1.1` 中照常使用。
- 去掉或者改变已有的内容时，前面的数字加一。为 `1.x` 写的，在 `2.0` 中不能使用，要修改以后才行。

`cerdr` 写编写时用的版本，也就是最低需要的。只用到 `1.0` 的内容时写 `"1.0"`，这样旧一些的 cerdr 也能用。不写时当作 `1.0`。

版本不合时，cerdr 不使用这个 mod 或 layout，在窗口底部说明应当更新哪一边：mod 换成下一个能提供同样功能的，layout 继续用原来的，或者换成默认的。从 git 仓库安装时，版本不合的不会装上。

## 注意

- 由 `workspace.new` 等功能临时打开、盖住工作区的面板，背景是透明的，需要自己画背景并接住点击，通常使用 `PopupBox`。
- 只引用 `Cerdr` 和[能使用的 Qt 模块](#能使用的-qt-模块)，不引用 `Cerdr.Shell`。颜色和字体使用 `Cerdr.theme`。加粗写 `font.weight: Font.DemiBold`，写 `font.bold` 时有些字体的汉字会糊成一团。
- Repeater 或 ListView 直接使用 `Cerdr.workspaces` 时，项目增减不会重建其余的项；使用 `.order` 时顺序变化会重建全部。
- `cerdr --safe` 只加载自带的 mod。
- 还不能取得 `Cerdr.call` 的结果。
