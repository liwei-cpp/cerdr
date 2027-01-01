# Writing mods

[中文](../writing-mods.md)

For people and agents. It also covers how to write layouts and themes. Only what already works is described here; for the reasons behind the design see [mod-design.md](../mod-design.md) (in Chinese).

## Getting started

A mod is a folder in `~/.config/cerdr/mods/<id>/` with at least two files. Changes take effect as soon as you save, without reopening the window. A mod written only in QML does not need to be compiled.

`mod.json`:

```json
{
  "id": "compact-list",
  "cerdr": "1.0",
  "title": "Compact list",
  "main": "Main.qml",
  "provides": ["workspace.list"],
  "area": "left",
  "scope": "window"
}
```

The root element of `Main.qml` must be a `Panel`:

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

Examples you can run: [compact-list](../../examples/mods/compact-list) (replaces the bundled list), [pdf-reader](https://github.com/liwei-cpp/cerdr-mods/blob/main/mods/pdf-reader) (a standalone reader with its own function and trigger rule), [side-by-side](../../examples/mods/side-by-side) (shows code changes side by side; it provides the same function as the bundled Review, and you can switch between them in the title bar), [code-view](../../examples/mods/code-view) (views code, colored by C++; compile it first), and the bundled [mods](../../mods). Copy one to the folder above to use it, or give it another `id` to change it:

```sh
mkdir -p ~/.config/cerdr/mods     # the background program also creates it when it first starts
cp -r examples/mods/compact-list ~/.config/cerdr/mods/
```

## mod.json

Fields with mistakes are reported at the bottom of the window. The rest still work.

| Field | Description |
|---|---|
| `id`, `title`, `main` | Required. `id` is the same as the folder name and must not be the name of a bundled mod. A mod with only `languages` has no interface and leaves out `main` |
| `cerdr` | The version of the interface it is written for, now `"cerdr": "1.0"`, see "Interface version" below |
| `description` | What it can do, in a sentence or two. Shown when the user presses Ctrl+F1 in its panel |
| `icon` | Icon file, shown at 16×16. SVG is recommended, with colors written as `currentColor`, so that it is clear in both dark and light themes. Without one, the first letter of the title is shown |
| `plugin` | Module name of the C++ part, see "The C++ part" below |
| `provides` | The functions it provides, see [functions](../../functions). It may have none; users can still open it from the toolbar and the menus |
| `area` | Suggested place. The layout and the user have the final say: `left`, `main`, `right` (default), `top`, `bottom` |
| `scope` | `workspace` (default): one for each workspace. `window`: one shared by the whole window. `panel`: one for each panel, only for title bars, see below |
| `multiple` | `true` if several can be open in the same workspace |
| `options` | What layouts and users can adjust, see "Options" below |
| `parts` | Parts whose look layouts and users can change, see "Parts" below |
| `languages` | Language support, see "Language support" below |
| `minimum` | The smallest size at which it works well. When several are open, this decides between side by side, stacked and tabs. For example `{ "width": 500, "height": 300 }`; the default is 320 × 240. Mods that show a terminal can write `{ "columns": 80, "rows": 12 }` |

### Options

Options let layouts and users adjust the look without changing code. Whatever is not listed here cannot be adjusted, so you need not worry about it breaking your mod:

```json
"options": {
  "columns": { "type": "int", "default": 2, "min": 1, "max": 6, "description": "Number of columns" },
  "mark": { "type": "string", "default": "dot", "values": ["dot", "bar"], "description": "Show the state as a dot or as a bar on the left" },
  "picture": { "type": "path", "default": "", "description": "Picture shown at the top" }
}
```

- Read them in QML with `root.options.columns`, where `root` is the `Panel`. In a binding they follow changes at once, without reloading the mod.
- Types are `string`, `int`, `number`, `bool`, `color` and `path`, and arrays of them such as `path[]`. Every option needs a `default`. `description` is for the people filling them in, and AI relies on it too when it makes styles. Numbers can be limited with `min` and `max`, and strings can list the allowed ones in `values`.
- `path` is a file, such as a picture, and can be used directly as the `source` of an `Image` or `Icon`. An empty `default` means none. `path[]` is a set of files; use it with `pick()` of `Panel` to choose a fixed one for each panel.
- Colors and fonts need not be options: use `Cerdr.theme` and they follow the theme. Neither do heights, borders and backgrounds, see "Parts" below. Options suit content and arrangement, such as what to show, or whether a list goes on the left or at the top.

How to fill them in is described in "Icons, options and parts" below.

### Parts

Name the pieces of your interface, and layouts and users can change their background, border, height and text, much like writing CSS, without changing code or what the mod does:

```json
"parts": {
  "note": { "description": "A finished comment" },
  "fileRow": { "description": "Title row of a file", "like": "item" }
}
```

In QML use `Part` instead of `Rectangle` and `PartText` instead of `Text`, and write the original look. cerdr replaces the things a style specifies:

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
    PartText { look: note.look; x: note.look.padding ?? 10; text: "Title" }
    PartText { look: note.look; detail: true; text: "Details" }
}
```

- The original look of a `Part` goes in `fill` (background), `corner` (corner radius), `line` and `lineWidth` (border, none by default). Do not set `color`, `radius` or `border`, or styles will have no effect.
- `hovered` and `selected` say whether the mouse is over it and whether it is selected. `mark` is what shows the selection: `fill` (default), `border` or empty. If a style does not say how a selected part looks, this one thing keeps the mod's original look, so that the selection stays visible.
- `look` is what the style specifies, with the names in the table below. Anything not specified is `undefined`. Heights, the space at the sides and the distance between items have to be used by the mod itself, for example `look.height ?? 32`.
- `PartText` has `look`, `detail` (secondary text), `ink` and `size` (the original color and size). Put colors with a special meaning, such as errors, in `meaning`; styles do not change them.
- Use the shared controls where you can, and do not declare them: besides buttons, input fields, popup boxes and list items (`ListRow`), there are icon buttons (`IconButton`), tabs and bars. The last two have no ready-made control; set the `name` of a `Part` to `tab` or `bar`. Only name parts that are unique to your mod, such as a finished comment in Review.
- When the whole panel is one bar, make the background of the panel transparent if a style specifies one, or there will be two layers: `background: bar.look.fill === undefined ? Cerdr.theme.sidebar : "transparent"`.
- `like` names the shared control the part resembles; what is not specified looks like that control. `except` lists what should not follow it. Names must differ from those of the shared controls.
- Other people use the names, so do not change them without need.

### Functions

A function only says what can be done, what input it needs and what it returns. Mods declare the ones they can do in `provides`. The bundled ones are in [functions](../../functions). A mod can also bring new functions in its own `functions/` folder, one file each, named `<id>.json`:

```json
{
  "id": "pdf.view",
  "version": 1,
  "title": "View a PDF",
  "description": "Opens a PDF file for the user to read, optionally at a given page.",
  "agent": true,
  "input": {
    "file": { "type": "path", "required": true },
    "page": { "type": "int", "description": "Starts at 1" }
  }
}
```

| Field | Description |
|---|---|
| `id`, `version`, `title`, `description`, `input` | Required. `version` is a whole number starting at 1; `input` may be an empty object. If you share a function, put your own name in front of the `id`, such as `acme/db.query`, in the file `functions/acme/db.query.json` |
| `output` | The result, in the same format as `input`. Without it, the work counts as done once the panel is open |
| `agent` | `true` if it is suitable for agents: it is listed by `cerdr functions` and, once the user agrees, written into the guide for Claude Code. The `description` must let an agent judge when to use it |

Each input and output has `type`, `required`, `default` and `description`. The types are those of options, plus `object`, whose content is described in `fields`, for example `object[]`. For a complete example see [diff.view](../../functions/diff.view.json) and [review](../../mods/review), which provides it. Later you may only add fields that are not required; to remove a field or change its meaning, use a new `id`.

Agents and scripts use functions in a terminal like this:

```sh
cerdr functions                       # which functions there are, with their input and output
cerdr call diff.view --repo . --wait  # open the panel and wait for the result
```

A mod can provide several functions, but each time it should do only the one that was called, and nothing else along the way. For example, `diff.view` only shows changes and takes comments, and does not modify files; `edit.confirm` only approves, or rejects with comments. If the user wants to edit, open the file separately, as an independent `text.edit`: use `Cerdr.trigger("click.path", { path, line })`, and cerdr chooses a mod that can open it. This is a convention; cerdr does not check it.

A mod that provides [edit.confirm](../../functions/edit.confirm.json) shows a comparison before an agent writes a file, and asks the user to decide. A mod can provide both this and `diff.view`; when `input.after` has a value, it is the former. For an example see [side-by-side](../../examples/mods/side-by-side). It differs from other functions in these ways:

- Approve with `complete({ accept: true })`. If there are comments, `accept` is `false`, and the comments are given to the agent.
- When the user presses the shortcut for approving (Ctrl+Shift+Enter), `Panel` emits the signal `agreed`. Handle it with `onAgreed`, the same way as a click on the approve button. To show the shortcut, use `Cerdr.shortcuts["edit.accept"]`.
- The user may also cancel in the terminal, and then `call` becomes empty. The panel stays, waiting for the next change. So while `call` is empty, do not let the user write anything, and do not count anything as unsubmitted. When `call` changes, clear the previous comments.

### Trigger rules

Trigger rules decide which function a click or key uses. A mod can bring its own in `triggers.json` in its folder. For example, to open PDF files when their names are clicked in a terminal:

```json
[
  { "on": "click.path", "match": "*.pdf", "call": "pdf.view", "input": { "file": "$path" } }
]
```

| `on` | When |
|---|---|
| `click.path` | Ctrl+click on a file in a terminal. `match` limits the file names with wildcards |
| `click.folder` | The same for a folder. Folders in terminals are normally not clickable; they are once there is such a rule |
| `click.url` | Ctrl+click on a web address in a terminal |
| `key:ctrl+shift+y` | The shortcut is pressed. If it is already taken, the one from the mod has no effect |
| `button` | The button of this function in the toolbar is pressed |

| Variable | Meaning |
|---|---|
| `$path`, `$line`, `$url` | The clicked file or folder (absolute path), the line number, the web address |
| `$pane.cwd`, `$pane.repo` | The folder of the panel in use, and the root of the git repository it belongs to |

- A variable must be the whole value; it cannot be joined with other text. If it has no value, that input is left out; if the input is required, the function is not called and the reason is shown.
- The first matching rule is used: first the user's `~/.config/cerdr/triggers.json`, then those of mods, then the [bundled ones](../../triggers.json). `"call": null` means the shortcut is not used, and the key goes to the panel.

### Language support

To let the editor check a language, jump to definitions and complete code, just say which files use which language server (LSP, also used by VS Code). No code is needed. For example `mods/lang-python/mod.json`:

```json
{
  "id": "lang-python",
  "title": "Python language support",
  "languages": [{
    "id": "python",
    "extensions": [".py", ".pyi"],
    "server": ["pyright-langserver", "--stdio"],
    "install": "npm install -g pyright"
  }]
}
```

| Field | Description |
|---|---|
| `id` | Required. The name of the language in LSP |
| `extensions` | Required. Endings of file names, in upper or lower case |
| `server` | Required. The program and its arguments; it communicates over standard input and output. It runs on the machine where the file is, in the root of the project, so arguments can contain relative paths. `{needs}` is replaced with the folder of the file found by the next field |
| `needs` | At least one of these files must exist in the folder of the file or above it, up to the root of the project. Otherwise the project is taken as not built yet, and the server is not started |
| `unbuiltSign` | If a reported problem contains this text, the project is also taken as not built yet, and no problems are shown for this file |
| `unbuilt` | Tells the user what is missing and how to get it when the project is not built yet |
| `install` | Tells the user how to install the server when it is missing. cerdr does not install it |

It is used for checking, hover information, jumping and completion; the language server itself reports which of them it can do. Coloring is done by the editor. If several mods cover the same kind of file, those installed by the user come first, then the one installed earlier. For examples see [lang-cpp](https://github.com/liwei-cpp/cerdr-mods/blob/main/mods/lang-cpp/mod.json) and [lang-qml](https://github.com/liwei-cpp/cerdr-mods/blob/main/mods/lang-qml/mod.json).

### Modules of Qt you can use

Besides `Cerdr` you can use these QML modules of Qt, which every released cerdr includes: `QtCore`, `QtQml`, `QtQml.Models`, `QtQuick`, `QtQuick.Controls`, `QtQuick.Dialogs`, `QtQuick.Effects`, `QtQuick.Layouts`, `QtQuick.Particles`, `QtQuick.Pdf`, `QtQuick.Shapes`, `QtQuick.Window`. Show web pages with `WebPage`; do not use `QtWebEngine` directly. A mod that uses anything else does not open on computers where it is not installed.

## The C++ part

Things that are too slow or impossible in JS, such as parsing large files or coloring code, can be written in C++ as a standard QML module of Qt and used with `import` in `Main.qml`. For a complete example see [code-view](../../examples/mods/code-view); copy its [CMakeLists.txt](../../examples/mods/code-view/CMakeLists.txt) and change the names.

1. Write `"plugin": "CodeView"` in `mod.json`. It is both the module name and the subfolder of the compiled result. It starts with a capital letter, must not start with Qt or Cerdr, and must not be the same as that of another mod.
2. Write `Q_OBJECT` and `QML_ELEMENT` in the class, each on its own line.
3. Compile in the folder of the mod. The name of the build folder starts with `.`, so cerdr does not watch it:

```sh
cd ~/.config/cerdr/mods/code-view
cmake -B .build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build .build
```

- You need the development files of Qt, in a version no newer than the one cerdr uses. If you are told to recompile after an update of Qt, run the commands above again.
- Changes to QML take effect at once. After recompiling the C++ part, reopen the window; terminals and agents are not affected.
- Do not overwrite a library that is in use with `cp`, or the window will crash. Delete the old one before copying; the commands above already do so.
- The library cannot use the C++ code of cerdr. QML passes what it needs through properties. Keep reading and writing files with `readFile` and `writeFile`, not directly, or it will not work on remote machines later.
- A fault in C++ crashes the whole window, but not the agents. See "When something goes wrong" below.

## How mods are opened

- `⋯` at the right of the toolbar, or Ctrl+Shift+P: lists all mods and opens one in the current workspace. Recently used ones have their own buttons; press again to close. If another mod is already doing what it does, it takes the place of that one, so you never get two.
- "More…" in the new menu (Ctrl+Shift+N): lists the same mods and creates a workspace with the chosen one as its main panel. Ones you use often can be shown directly in the menu: add an entry such as `{ "title": "PDF", "mod": "pdf-reader" }` to `newMenu` in `~/.config/cerdr/settings.json`.
- Shortcuts: add a rule to `~/.config/cerdr/triggers.json`, such as `{ "on": "key:ctrl+shift+y", "call": "pdf.view", "input": { "file": "/path/a.pdf" } }`.

## Panel

| Member | Description |
|---|---|
| `input` | What was passed in when it was opened, always an object. It is ready when the panel is created. It changes when the panel is opened again; handle that with `onInputChanged` |
| `title` | Name shown in lists and elsewhere, such as a file name. Defaults to the title of the mod |
| `icon` | Icon shown in the title bar in front of the title, such as the type of a file or the portrait of an agent. None by default. The path starts from the folder of `mod.json`. It is not the `icon` in `mod.json`, which stands for the whole mod and is used in the toolbar and menus |
| `file` | Absolute path of the file open in the panel, empty if there is none. Once set, the title bar has buttons for copying the full path and opening its location; you need not make your own |
| `shortcuts` | The shortcuts that work right now, listed when the user presses Ctrl+F1, for example `shortcuts: [{ keys: "F12", text: qsTr("Go to definition") }, { keys: ["PgUp", "PgDown"], text: qsTr("Turn pages") }]`. This is only for display; you still handle the keys yourself. Write keys like `Ctrl+Shift+C`, `Alt+Left` or `Ctrl+Click`; arrows and clicks are shown in a nicer form. If they depend on the state, write a binding, and leave out the ones that do not work |
| `pick(list)` | Picks a fixed item from an array, for example `icon: pick(options.faces) \|\| ""`. The same panel always picks the one at the same position, also after a restart. An empty array gives no result. Different panels may pick the same one. Lists can call the method of the same name on the panels in them |
| `options` | Current values of the options, see "Options" above |
| `background` | Background of the whole panel, drawn by cerdr; `Cerdr.theme.background` by default. Do not draw a rectangle that fills the panel: the background may be transparent, two layers look different, and it would hide the background picture of the layout |
| `workspace` | The workspace it belongs to. Empty when `scope` is `window`; use `Cerdr.workspaces.current` then |
| `focusItem` | The element that receives input when the panel gets the keyboard focus. If not set, the panel needs no keyboard, and the focus goes back after a click. When the user opens a panel, cerdr gives the keyboard to this element. Do not call `forceActiveFocus()` yourself after loading content: when an agent opened the panel or it is being reloaded, the user may be typing in a terminal |
| `dirty` | Set it to `true` when closing now would lose something; the user is then asked before closing or switching to another mod. It should be `false` when nothing would be lost, or the user has to answer an extra question every time |
| `dirtyReason` | What would be lost, shown in the question, such as "2 comments have not been submitted". A general text is shown without it |
| `status` | What it is doing, shown in lists and on tabs, for example `status: ({ state: "working", text: "Running tests", progress: 40 })`. `state` is `idle`, `working`, `blocked` (waiting for the user), `done` (becomes `idle` once the user has seen it), `error`, `interrupted`, `notice` or `ended`. Panels that need the user are counted in `Cerdr.workspaces.waiting`. `kind`, `text`, `progress` (0 to 100) and `since` are optional. Mods that show a terminal write `status: terminal ? terminal.status : ({})`. If `status` is never written, it is that of the terminal in the panel (`input.term`), or empty without one. Mods do not run while the window is closed, so they have no state then |
| `function` | The function it is doing, such as `"file.preview"`; empty when the user opened the mod directly. Mods with several functions use it to tell them apart, as `root.function`. It may change when the panel is opened again; read it in `onRequestsChanged`, where it is already the new one |
| `requests` | How many times it has been asked to open. It goes up each time, even if `input` stays the same, so put what must happen on every opening in `onRequestsChanged`. It does not change when the window is reopened: keep the one you have handled in `savedState` to find out whether any are still unhandled, such as one from an agent while the window was closed |
| `keepOpen` | If `true`, the panel stays after `complete()`, `fail()` or a cancelled call. Use it when the panel holds other content as well, such as files the user opened |
| `savedState` | State that can be stored as JSON, given back when the window is reopened or the mod is updated. Assign it as a whole when changing it, for example `savedState = { text: "…" }`. It is also given back when the user switches to another mod and returns. You never receive what another mod saved |
| `close()` | Closes the panel. If someone is waiting for a result, they get "cancelled" |
| `openAbove(function, input)` | Like `Cerdr.call`, but the temporary panel opens above this one, and closing it returns here, for example the layout list opened from the settings. Only for temporary panels whose `scope` is `window`. With `Cerdr.call`, the new one replaces this one |
| `call` | The number of the call when an agent or script is waiting for the result, otherwise empty. An open panel may receive a new call, and the content may have changed; read it again in `onCallChanged` |
| `complete(result)` | The work is done. Fill in the result as described by the `output` of the function. The panel closes |
| `fail(reason)` | It cannot be done; the reason is given to whoever is waiting. Has no effect when nobody is waiting |
| `exec({ argv, cwd, timeout }, r => …)` | Runs a command on the machine of the workspace. `cwd` defaults to the folder of the workspace, `timeout` to 30000 milliseconds. Afterwards `r` has `code`, `out`, `err` and `truncated` (more than 4 MB of output). If it could not be run, `r.error` is the reason. There is no callback after the panel has closed |
| `readFile(path, r => …)` | Reads a text file on the machine of the workspace; `path` is absolute. `r` has `text`, `version` (the version of the content, to be handed back when saving) and `writable`. If it cannot be read, `r.error` is the reason and `r.code` the kind: `no_file`, `not_text` (not UTF-8 text), `too_big` (more than 5 MB) or `failed` |
| `fileUrl(path)` | The address of a file on the machine of the workspace, for the `source` of an `Image` or a page in `WebPage`. Folders end with `/`, and files in them can be given as relative paths. Do not build `file://` yourself, or it will not work on remote machines later. Empty if it cannot be shown now |
| `writeFile({ path, text, version }, r => …)` | Saves. `version` is what you got from reading or the last save; leave it out for a new file. On success `r.version` is the new version. If someone else has changed the file since, nothing is written and `r.code` is `changed`, or `gone` if the file no longer exists: tell the user first, and to overwrite it, read it again and save with the version you get |
| `removeFile({ path, version }, r => …)` | Deletes; otherwise the same as `writeFile`. If there was no such file, leave out `version`; that counts as success too. In `ownFolder`, folders that become empty are deleted as well |
| `ownFolder(r => …)` | The folder `r.folder` where this mod keeps its own files. It is in the data folder of cerdr, not in the user's project; the bundled notes use it. There is one for each worktree (outside git repositories, one for each folder), and it stays after the mod is uninstalled or the worktree deleted. It may not exist yet; `writeFile` creates it. Get it again when `workspace.folder` changes, for example because the user went to another folder in the terminal |
| `pasteImage(folder, r => …)` | If there is a picture on the clipboard, stores it in `folder`, creating the folder if needed, and returns `true`. `r.paths` are the stored files, named by time, never overwriting anything. If there is no picture, it does nothing and returns `false`; paste text as usual then. It works for screenshots, pictures from web pages and picture files copied in a file manager. Several files may be copied; the originals are left alone. `Cerdr.clipboardImage` says whether there is a picture on the clipboard now |
| `leaving()` | Signal: the panel is about to close, or the window to quit. You can save one last time, but will not receive the result. For mods that save automatically and need not ask the user; if something would be lost and the user should be asked, use `dirty` |
| `watchedFiles` | Files to keep an eye on (an array of absolute paths, not only text files). While the panel is visible, the signal `fileChanged(path)` is emitted within a second when one of them changes. They are not checked while it is hidden, but caught up on when it is shown again. Each file is also reported once at the beginning. Read the file again and compare `version`: it may be your own save, or it may have been changed back |
| `startLanguage(path, r => …)` | Starts a language server for a file; language support decides which one. `r.server` is its number and `r.root` the folder of the project; empty if there is none. There is only one for each language in a project, with the same number. It cannot be started when `r.code` is `not_installed` or `not_built` (the project has not been built yet). It ends when the panel closes |
| `tellLanguage(server, message)`, `stopLanguage(server)` | Sends a message (LSP JSON; cerdr adds the length in front); ends it. Its messages arrive with the signal `languageSaid(server, messages)`, in order, each a piece of JSON. When it ends by itself, there is the signal `languageEnded(server, reason)`; an empty `reason` means the connection to it was lost, and it can be started again |
| `restart()` | Runs the ended terminal in the panel again |

## Cerdr

| Member | Description |
|---|---|
| `Cerdr.workspaces` | All workspaces. Can be used directly as a model; the `workspace` of each item is a `Workspace` |
| `.current`, `.order`, `.waiting`, `.count` | The current one; all in the order shown (those of the same project together, not changing with their state); those waiting for the user, the most urgent and longest waiting first; how many there are |
| `.selectNext(1)`, `.selectWaiting()` | Switches to the next one, or the next one that is waiting. To switch to a particular one, use its own `select()` |
| `.create({folder, command, name}, r => …)` | Creates one. An empty `command` opens a shell; with `mod`, that mod is the main panel and there is no terminal |
| `Cerdr.agents` | The agents in all workspaces. Can be used as a model; the `agent` of each item is an `Agent`. Also `.items` and `.count`. Already in the order shown: needs you, done, working, idle |
| `Cerdr.terminals` | All terminals. Can be used as a model; the `terminal` of each item is a `Terminal`. Also `.find(address)` |
| `Cerdr.call(function, input)` | Uses a function; cerdr chooses the mod and opens the panel |
| `Cerdr.mods` | All mods the user can open, each with `id`, `title`, `description` (may be empty), `icon`, `multiple` and `scope` |
| `Cerdr.toolbar` | Buttons of the toolbar, each with `mod`, `function`, `title`, `icon` and `multiple` |
| `Cerdr.functions` | All functions, for example `Cerdr.functions["diff.view"]`, with `title`, `providers` (the mods that can provide it, the one used next first) and `pinned` (the one always used, empty if there is none) |
| `Cerdr.shortcuts` | Shortcuts of functions, for display. For example `Cerdr.shortcuts["workspace.new"]` is `Ctrl+Shift+N`; empty if there is none |
| `Cerdr.layout` | The layout in use: `id` is its name, empty in safe mode; `adjusted` says whether the user has moved panels. Restore it with `Cerdr.call("layout.restore")`, or save it under a name with `Cerdr.call("layout.save", { name })`. `options` are what the user can choose, each with `id`, `value` (the current one) and `texts` (how `values` are shown), and otherwise as in the layout file; change one with `Cerdr.call("layout.set", { name: id, value })`, restore all defaults with `Cerdr.call("layout.reset")`. `foldSide` says on which side of the window the column with the workspace list is, `left` or `right`, and is empty when it cannot be collapsed; `folded` says that it is collapsed. Collapse or expand it with `Cerdr.call("layout.fold")` |
| `Cerdr.layouts` | All layouts to choose from, each with `id`, `title`, `current` (in use), `problem` (why it cannot be used, otherwise empty) and `missing` (mods it uses that are not installed, each with `mod` and `from`). Switch with `Cerdr.call("layout.use", { name: id })`; `Cerdr.call("layout.install", { name: id })` asks the user whether to install the missing ones |
| `Cerdr.open(mod)` | Opens it in the current workspace. If only one can be open and it already is, goes to it; if another mod is already doing what it does, takes its place |
| `Cerdr.toggle(mod, function)` | The same as pressing the toolbar button: opens it if it is not shown, closes it if it is |
| `Cerdr.panelFor(mod)` | The panel `open` would go to or replace; empty if it would open a new one |
| `Cerdr.trigger(on, values)` | Handles a click by the trigger rules: `("click.path", { path, line })` (file), `("click.folder", { path })` (folder) or `("click.url", { url })` |
| `Cerdr.notify(text)` | Shows a message at the bottom of the window |
| `Cerdr.compare(before, after)` | Compares two texts by line. The result has the format of the hunks starting with `@@` in `git diff`; empty if they are the same |
| `Cerdr.clipboardImage` | Whether there is a picture on the clipboard; if so, paste with `pasteImage` of the panel |
| `Cerdr.language(path)` | The language support for this file, with the fields described in "Language support"; `null` if there is none. Start it with `startLanguage` of the panel |
| `Cerdr.fonts(fixedOnly)` | The names of the fonts installed on this computer; the parameter is optional |
| `Cerdr.shortPath(path)` | The path for display, with the home folder as `~` |
| `Cerdr.theme` | The current theme. Colors: `background`, `canvas` (behind the panels), `sidebar`, `popup` (menus and others that cover something, opaque), `input`, `raised`, `hover`, `selected`, `border`, `accent`, `accentBackground`, `text`, `textStrong`, `textDim`, `textNote`, `icon`, `working`, `waiting`, `done`, `error`, `noticeBackground`, `warningBackground`, `addedBackground`, `removedBackground`, `scrollbar`, and for terminals `terminalBackground`, `terminalText`, `terminalSelection`; `dark` (the background is dark, for when you have to choose colors yourself); `terminalFont`, `terminalFontSize` (points); `fontSize`, `smallFontSize` (pixels); `gap`, `radius` (the distance between panels and their corner radius in pixels, handled by cerdr and rarely needed by mods). The user may change the theme at any time; bindings follow |
| `Cerdr.settings` | The user's `settings.json`, see below |
| `Cerdr.interfaceLanguages` | The languages the interface can use, each with `id` (written to `language`) and `name` (in that language itself) |
| `Cerdr.changeSetting(name, value)` | Writes what the user chose in the interface to `settings.json`. Takes effect at once and keeps the comments in the file. `null` removes the entry, which restores the default. Only `language`, `focus` and `sounds` can be changed; if it fails, the reason is shown at the bottom of the window |
| `Cerdr.worktrees` | Git worktrees. `look(folder, r => …)` looks at a folder; `r` has `repo` (empty outside a git repository), `branch`, `project` and `changes` (the number of uncommitted changes). `list(folder, r => …)`: all worktrees of the project it belongs to; `r` has `project` and `worktrees`. Each of these has `path`, `branch`, `by` (who created it: `cerdr` or `claude`, empty if unknown), `changes` and `commits` (the number of uncommitted changes, and of commits found nowhere else), `users` (programs using it), `removable` (it can be deleted), `suggested` (deleting it loses nothing) and more. `remove(some of them, r => …)` deletes them; if some were not deleted, `r.note` says why. Uncommitted changes are lost, so show them to the user and get their agreement first. To create one, use `Cerdr.workspaces.create({ folder: folder, worktree: { branch: "" } }, …)`; an empty branch name is chosen automatically |
| `Cerdr.guide` | The guide for agents, for replacing the bundled question: `agent`, `file`, `functions`, `installed`, `edited`, `answer(choice, r => …)` |
| `Cerdr.styles` | Styles of the mods in the current layout, for replacing the bundled list. `mods`: those that can be adjusted. The first is always the shared controls (its `id` is `controls`, and it has no icon). Each has `id`, `title`, `icon`, `from` (where the current one is written: `layout`, `user` or `settings`; empty for the original look) and `earlier` (those used before, each with `version` and `icon`). `unused`: mods the layout has styles for that are not installed. `generate([mod…], r => …)` asks AI to make styles. It goes to the agent that made styles before if that one is idle, and otherwise opens a terminal. It uses the user's quota, so call it only when the user clicks. `adjust(mod, r => …)` changes a style as the user asks; `reset(mod, r => …)` restores the original look; `use(mod, version, r => …)` goes back to an earlier one |
| `Cerdr.confirm` | Whether the user is asked before an agent writes a file; also used by the bundled question: `agent`, `available`, `on`, `set(on, r => …)`. Turn it on only after the user agrees |

- **Callbacks**: everything that has to be waited for is written the same way, `r => …`. An empty `r.error` means success. Otherwise it is the reason, and `r.code` is the kind of error. On success `r` holds the result.
- `Workspace`: `id`, `name` (given by the user, may be empty), `label` (for display: the name given by the user, the branch or the folder name, never the same twice in a project), `projectLabel` (the name of its project), `fullLabel` (the project plus `label`, for places that do not mention the project), `folder`, `branch`, `project` (the folder of the git repository, which is the main one for all its worktrees; the same as `folder` outside a repository), `machine`, `openMods` (mods the user opened), `adjusted` (the user has moved panels in it), `panels.items` (the open panels, each with `title`, `icon`, `file`, `shortcuts`, `function`, `mod`, `input`, `status`, `urgency`, `active`: the one the user is using, `confirms`: it is asking on behalf of an agent and was not opened by the user, and `hidden`: behind another tab or a maximized panel), `status` (that of the panel that most needs the user, or else of the one that is running), `urgency` (greater than 0 if it needs the user), `asks` (what an agent asks the user to do, such as "Review code changes", empty if nothing), `agents` (the agents in it, in a fixed order), `terminals`, `terminal` (the one that most needs the user, may be empty). Methods: `select()` switches to it, `close()` closes it (asking the user first if needed), `rename(name)`.
- The panels in it have four methods: `show()` shows it and goes to it, for example when it is behind another tab; `close()` closes it, asking the user first if needed; `use(mod)` switches to another mod; `pick(list)` picks a fixed item from an array, like that of `Panel`.
- `Agent`: a panel that reports what it is doing, that is, a terminal whose program reports its state, or a mod without a terminal that sets `status`. `panel` (the panel it is in; its name is `panel.title`), `workspace`, `terminal` (empty if it is not in a terminal), `asking` (the panel where it asks the user for something and waits for the result, such as a review; empty if there is none), `status` (while it waits for `asking`, it needs you), `group` (its group in the list: `waiting`, `done`, `working` or `idle`), `model` (the model it uses, such as "Opus 5.6", empty if unknown), `effort` (its effort level, such as "medium", empty if unknown), `contextUsed` (the number of tokens in the context, -1 if unknown). Methods: `select()` goes to it, or to the `asking` panel while it waits for that.
- The `status` of panels, workspaces, terminals and agents has the same format: `state` (`interrupted`: not finished before a restart; `notice`: there is a notification that has not been seen; `ended`: its program has ended; `unusable`: there is no working mod, only set by cerdr; empty without a state), `kind` (what it waits for when `blocked`: `permission`, `question`, `auth` or empty), `text`, `progress` (-1 if there is none), `since` (as in `Date.now()`), `urgency`. Use it to show states, and you need not care whether there is a terminal or another mod inside.
- `Terminal`: `address`, `label` (the name for display), `name` (given by the user), `title` (set by the program in it), `command`, `cwd`, `branch`, `project`, `repo` (the root of the working tree), `status`, `agent` (its program reports its own state, so it is an agent), `running` (a program is running in the foreground; `false` at the prompt), `program` (its name), `ended`, `exitCode`. Methods: `close()`, `rename(name)`, `paste(text)` (the same as pasting by the user; does not press Enter).
- `TerminalView`: an element that shows a terminal; set `term` to the address of the terminal. `background` is its current background, possibly transparent. It is usually given to the `background` of the panel; set `filled` to `false` then, so that it does not draw its own. Web addresses and file paths are underlined under the mouse, and all of them are after holding Ctrl alone for 0.3 seconds, but only those that a mod can open by the trigger rules at the moment. With Ctrl held, the pointer becomes a hand, and a click emits `linkActivated(on, values)`, which can be passed straight to `Cerdr.trigger`. `scrollPosition` and `scrollSize` (both 0 to 1) say which part of the history is shown, and `scrollTo(position)` scrolls there, for example to draw a scroll bar.

## User settings

`~/.config/cerdr/settings.json` may contain comments and takes effect as soon as it is saved. `layout`, `language`, `focus` and `sounds` can also be chosen under "Settings…" in the `⋯` menu. Defaults are used for what is not written:

| Field | Description |
|---|---|
| `layout` | Which layout to use, `main` by default. Choosing one with Ctrl+Shift+L writes it here |
| `language` | The language of the interface, such as `en` or `zh`. Follows the system if not written. Takes effect when the window is reopened, see "Translation" |
| `newMenu` | The entries of the new menu, each with `title` and either `command` (run in a terminal) or `mod` (as the main panel), and optionally `input` |
| `worktreeFolder` | Where new git worktrees are created, `~/.local/share/cerdr/worktrees` by default |
| `theme` | Which theme to use, see below. Layouts can set it too; the user's setting comes first |
| `styles` | Icons, options and parts of the mods, used in all layouts, see below |
| `sounds` | Sounds for when an agent is done (`done`), waits for the user (`blocked`) or fails (`error`), and for ordinary notifications (`notice`). Each is a sound file, `true` (the bundled one) or `false` (none); `"sounds": false` turns all of them off. Layouts can set them too; the user's settings come first |
| `focus` | Which panel gets the keyboard: `"click"` (default) is the one clicked, `"hover"` the one under the mouse, changing as the mouse moves from one panel to another |

### Themes

`dark` (default), `light` and `night` (dark blue with gold) are bundled. To use one:

```json
{ "theme": "light" }
```

```json
{ "theme": { "base": "light", "accent": "#b5531f", "terminalFont": "JetBrains Mono", "terminalFontSize": 12 } }
```

- In an object, `base` is the theme to start from and the rest are changes. Without `base`, the changes apply to the theme of the layout, or to `dark` if the layout has none.
- Put your own themes in `~/.config/cerdr/themes/<name>.json`; they take effect as soon as they are saved. The three colors `background`, `text` and `accent` are enough, and the others are derived from them. All fields are in `build/share/cerdr/themes/dark.json`. A theme with the name of a bundled one is used instead of it, so you can also copy `dark.json` and change it.
- Write colors as `#rrggbb`, or `#rrggbbaa` with transparency. `terminalColors` are the 16 colors for programs in terminals.
- Fonts: `terminalFont` (terminals and the editor, `monospace` by default), `terminalFontSize` (points, 11 by default), `fontSize` (the interface, in pixels, 14 by default, from 10 to 18).
- `gap` is the distance between panels and to the edge of the window, and `radius` the corner radius of panels. Both are in pixels, 0 by default and at most 40. `canvas` shows in the gaps. When the color `background` is transparent, so are panels and terminals, and the background picture of the layout shows through. The editor and menus are always opaque.
- If a change makes things unreadable, open cerdr with `cerdr --safe`, which only uses the bundled `dark`.
- Colors chosen by the programs in terminals do not change. With "Auto (match terminal)" chosen in `/theme`, Claude Code picks dark or light by the background of the terminal.

## Layouts

A layout decides where panels go and how they look. For examples see the bundled [main.json](../../layouts/main.json) and [night](../../examples/layouts/night). Put layouts in `~/.config/cerdr/layouts/`, either as `<name>.json` or as a folder `<name>/layout.json` that also holds the pictures, sounds, icons and effects. Paths start from where `layout.json` is. The layout in use takes effect as soon as it is saved, and open panels move accordingly.

| Field | Description |
|---|---|
| `cerdr` | The version of the interface it is written for, see "Interface version" below |
| `title` | The name shown in the list; the file name if not written |
| `window` | Where the panels shared by the whole window go, such as the lists on the left and the toolbar, see "Arrangement" below |
| `workspace` | Where the panels in a workspace go |
| `toolbar` | Fixed buttons of the toolbar, each with `function` or `mod`, and optionally `icon` |
| `panel` | The title bar and effects on every panel, see "Effects" below |
| `theme`, `sounds`, `styles` | The theme and sounds, written as in the user's settings; icons, options and parts of the mods |
| `mods` | Where to get the mods it uses |
| `options` | What the user can choose, see "Options" below |

All of them are optional; what is left out is the same as in the bundled `main`.

### Arrangement

`window` and `workspace` are trees: the items in a `row` go side by side, those in a `column` one above the other, and each item is either a place or divided further:

```json
"workspace": {
  "row": [
    { "column": [{ "function": "terminal.open", "open": true }, { "function": "text.edit" }] },
    { "function": "diff.view", "size": 760 },
    { "other": true }
  ]
}
```

| Field | Description |
|---|---|
| `function`, `mod` | Which function or which mod this place is for. Prefer functions, so that mods installed by the user are used too |
| `content` | Only for `window`, which must have it once as `true`: workspaces are shown here |
| `other` | `true` is the place for mods that are not mentioned. It can also be `"left"`, `"main"`, `"right"`, `"top"` or `"bottom"`, only for mods with that `area`. Without it they go to the far right, so any mod can always be opened |
| `size` | Size in the direction of its level: pixels if greater than 1, otherwise a fraction. Items without it share the remaining space evenly; the first of them is the main one, which gets the keyboard focus |
| `open` | Open it when a workspace is created; a number opens that many |
| `input` | The input when it is opened |
| `together` | How several panels in the same place are arranged: `"row"`, `"column"` or `"tabs"`. Without it, the available space decides |
| `line` | `false` removes the line between it and the next item |
| `image`, `fit` | A picture behind the panels, see "Background pictures" below |

- A place without an open panel takes no space. If the user has dragged panels, their arrangement comes first; the layout file is not changed.
- If you write `window` yourself, the workspace list shows the agents under each workspace by default. To have two separate lists, as in the bundled layout, add `agent.list` and tell the workspace list not to show them:

```json
"window": {
  "row": [
    { "column": [{ "function": "workspace.list", "input": { "agents": false } }, { "function": "agent.list" }], "size": 250 },
    { "column": [{ "function": "mod.bar", "size": 34 }, { "content": true }] }
  ]
}
```

- The user can collapse the column with the workspace list (Ctrl+Shift+B). The layout does not have to write anything for this, as long as the list is in a column of its own at the side. It is then only 48 pixels wide; the bundled list shows numbers, states and the pictures the layout gives it. If you write your own list, it should also change to icons or numbers when it is less than 64 pixels wide.
- Layouts do not contain mods. If yours uses mods that are not bundled, say in `mods` where to get them. Users who do not have them see this when they first use the layout, and can choose which ones to install:

```json
"mods": {
  "usage-chart": "https://github.com/someone/usage-chart",
  "notes": "https://github.com/someone/my-mods#mods/notes"
}
```

The address is a git repository: `https://`, `ssh://`, `git@` or a folder on this computer. What follows `#` is a subfolder of the repository, so one repository can hold several mods. It must contain a `mod.json` whose `id` is the name used here.

### Options

A layout can be a whole family: list a few options, the user chooses them with "Adjust…" in the layout list (Ctrl+Shift+L), and the layout decides its look by them, at once. Use options for the same style, and another layout for a different one.

```json
{
  "title": "Mine",
  "options": {
    "time": { "type": "string", "values": ["Night", "Day"], "default": "Night", "description": "Background" },
    "agents": { "type": "bool", "default": true, "description": "Separate list of agents" },
    "size": { "type": "int", "default": 14, "min": 10, "max": 18, "description": "Font size" }
  },
  "theme": { "base": { "$time": { "Night": "night", "Day": "light" } }, "fontSize": "$size" },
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

- Each item in `options` needs `type`, `default` and `description`; the last is the name shown to the user, so keep it short. They are shown in the order of the file.
- `"$size"`, for example, is replaced by the value of the option `size`, anywhere except in `options` and `title`.
- `{ "$name": { value: content } }` selects a piece by the value, only for `bool` and for `string` with `values`. The content can be anything, and can select again inside; for a value that is not written, the item is left out. It cannot share an object with other fields: to select several fields, write the value of each this way, or select the whole object.
- There are no comparisons, calculations, "and" or "or". cerdr checks all combinations, at most 256; if one of them does not work, the list says which.

| `type` | How it is chosen | Also needed |
|---|---|---|
| `bool` | A switch | |
| `string` | A choice | `values`, which is the text shown; its translations go in `i18n` |
| `int`, `number` | A slider, or typing the number | `min` and `max` |
| `color` | A color, written as `#rrggbb` or `#rrggbbaa` | |
| `font` | The fonts installed on this computer | With `"fixed": true` only monospaced ones, for the terminal |

What the user chooses is written to `~/.config/cerdr/styles/<layout>/options.json`, for example `{ "time": "Day" }`, which can also be edited directly. A trigger rule can change an option; without `value` it goes to the next one:

```json
{ "on": "key:ctrl+shift+b", "call": "layout.set", "input": { "name": "time" } }
```

### Icons, options and parts

Change the icons of the mods you use, fill in their options and change the look of their parts. The names are the `id`s of the mods; what can be filled in is in their `mod.json`. `controls` are the shared controls, used in all mods:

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

- The shared controls are `button`, `primaryButton` (the most important button, the same as `button` except for its colors), `iconButton` (icon buttons in the toolbar and title bars; corners, font, hover and selected are those of `button`), `tab` (the same as `iconButton`), `bar` (the toolbar, title bars and other bars), `input`, `check`, `popup`, `menu` (context menus, the same as `popup`), `noticeBar` (a note above the content) and `item` (an item in a list or menu). In the `parts` of a mod they apply only inside that mod, and come before those in `controls`.
- What can be written for a part:

| Name | Description |
|---|---|
| `fill`, `fillTo`, `across` | Background; the color it fades to, from top to bottom; from left to right instead |
| `border`, `borderWidth`, `sides` | Color and width (0–8) of the border; only some sides, such as `["bottom"]`, without round corners |
| `radius` | Corner radius |
| `image`, `edges`, `tile` | A picture over the background, stretched to fill; the width at the four sides that is not stretched, for ornamental borders; repeat the middle instead of stretching it |
| `shadow`, `shadowSize`, `shadowOffset` | Color of the shadow; the distance over which it fades, sharp at 0; how far it is moved to the lower right |
| `height`, `padding`, `spacing` | Height; the space at the left and right; the distance to the next item |
| `text`, `detail` | Colors of the main and secondary text |
| `font`, `fontSize`, `weight`, `letterSpacing` | Font; the size of the main text, which the others follow; weight (100–600); letter spacing |
| `hover`, `selected` | The look under the mouse and when selected, with `fill`, `fillTo`, `border`, `borderWidth`, `image`, `text` and `detail`. Without `hover`, a specified background becomes slightly lighter; without `selected`, the selection is still visible |

- Write colors as `#rrggbb`, or `#rrggbbaa` with transparency, or as the name of a theme color such as `accent`, which then follows the theme.
- Icons and options of type `path` are file paths that start from where `layout.json` is; `path[]` is an array of files. SVG is recommended for icons, with colors written as `currentColor`.
- Portraits follow the size of the title bar and are only 18 pixels by default. To see them clearly, make the shared control `bar` taller, for example `"height": 40`.
- Styles for a mod that is not installed are kept and take effect once it is. Mistakes are reported at the bottom of the window, and the mod's own look is used instead.
- The bundled mods have these options and parts, described in their `mod.json`:

| Mod | Options | Its own parts |
|---|---|---|
| `workspaces` (workspace list) | `detail`, `branch`, `mark`; `projectPictures`, `projectSize` (pictures of projects); `resting`, `working`, `blocked`, `figureSize` (pictures of agents) | `header` (the row at the top that collapses the list and opens the settings), `row` (a workspace), `agent` (an agent below a workspace), `group` (the title of a group), `line` (the line from the title to its workspaces, only drawn if `border` is written), `action` (the two items at the bottom) |
| `agents` (agent list) | `resting`, `working`, `blocked`, `figureSize` (pictures of agents) | `row` (an agent), `group` (the title of a group) |
| `toolbar` (toolbar) | `location`, `iconSize` | Uses the shared controls `bar` and `iconButton` |
| `panel-bar` (title bar) | `centered` | Uses the shared controls `bar` (`selected` is for the panel in use), `tab` and `iconButton` |
| `review` (Review) | `files` (the file list on the left or at the top) | `fileList`, `file` (an item in it), `fileRow` (the title row of a file), `note` (a finished comment) |
| `terminal` (terminal) | `agentIcons` (portraits of agents, a set of pictures shown in the title bar) | `notice` (the note after a program has ended) |

The lists can show pictures; there are none by default. If you write pictures for a particular mod, also name that mod in `window`, for example `{ "function": "workspace.list", "mod": "workspaces" }`. Otherwise a list the user has installed comes first, and the pictures are not used. While an agent works or waits for the user, its picture can come from two other sets. If all three sets are in the same order, it stays the same character; if `agentIcons` has that order too, so does the one in the title bar. GIF and WebP files move, and otherwise stay on their first frame. SVG files are drawn at the `width` and `height` written in them, which should not be smaller than the height shown, or they look blurred.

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

Users can write styles too, in the same format. In `styles` of `settings.json` they apply to all layouts. For one layout only, write them in `~/.config/cerdr/styles/<layout>/<mod>/style.json`, with only the part for this mod and the pictures next to it; delete the folder to go back:

```json
{ "icon": "review.svg", "options": {}, "parts": {} }
```

Each thing is decided separately, in this order: `settings.json`, what the user wrote for this layout, the layout, `mod.json`.

You can also ask AI to write them: open "Settings…" in the `⋯` menu and press "Adjust…" next to "Mod styles". The first item in the list is the shared controls. Other mods follow their look, so do them first. Afterwards run `cerdr styles` to check: it lists the styles each mod uses now and any mistakes. Add the name of a layout to check one that is not in use. `cerdr styles reset <mod>` (`controls` for the shared controls) puts away what the user wrote for this layout; you can go back to it later in the same list.

### Background pictures

They are written in the tree, and the pictures are in the folder of the layout, so that they update at once when replaced:

```json
"theme": { "gap": 8, "radius": 6, "background": "#0e1426c0" },
"workspace": {
  "row": [{ "function": "terminal.open", "open": true }, { "other": true, "size": 0.4, "image": "side.jpg" }],
  "image": "work.jpg", "fit": "cover"
}
```

- At the outermost level of `window` or `workspace`, the picture is behind the whole window or the whole workspace. At a place, it is only behind the panels there.
- `fit`: `cover` (default, fills and cuts off the rest), `contain` (shown completely), `stretch`, `tile` (repeated).
- The background of the panels has to be transparent for the picture to be seen, see "Themes" above.

### Effects

Things that only affect the look and are drawn over every panel, such as an animation while something runs, belong to the layout. They are not mods: they need not be installed, and are gone when the layout changes. Write one as a QML file in the folder of the layout; for an example see [Glow.qml](../../examples/layouts/night/Glow.qml):

```json
"panel": [{ "function": "panel.bar" }, { "effect": "Glow.qml" }]
```

- As in a mod, the root element is a `Panel`, and everything in `Cerdr` can be used. `target` is the panel it is on, and `target.status` its state, with the same members as `status` above. `target.active` says whether the user is using it, for example to draw a different border.
- It has the size of the panel, including the title bar. Its background is transparent; do not fill it, or it covers the content.
- It is only for looking at: the mouse and keyboard are handled by the panel below, and `MouseArea`, `HoverHandler` and `focusItem` do not work here.
- Pass what should be adjustable in `options`: `{ "effect": "Glow.qml", "options": { "speed": "$speed" } }`. Values are text, numbers, `true` or `false`, read as `root.options.speed`. It is not reloaded when they change.
- Every repaint repaints the whole window. Run animations only when needed, and stop them when `visible` is `false`. Use a `Timer` to control the repaints per second; 20 are usually enough.

## Controls

`Cerdr` has a few common controls that look the same as in the bundled mods. They are ordinary QML elements; set their size and position as usual.

| Control | Description |
|---|---|
| `TextButton` | A button: `text`, `primary` (the most important one, in the accent color), `chosen` (Enter presses it; the mod handles the key), `padding`; emits `clicked()`. Faded with `enabled: false` |
| `Part`, `PartText` | A named part and the text in it, see "Parts" above |
| `ListRow` | An item in a list that changes color under the mouse and when selected: `selected`, `size` (used when a style gives no height, 34 by default), `mouseOver`. It is a `Part` named `item`; use `PartText` for its text |
| `IconButton` | An icon button that normally has no background: `icon`, `label` (text shown without an icon), `iconSize`, `selected` (already open), `tint` (a color with a special meaning, not changed by styles), `around` (the `look` of the bar it is in; the icon follows its text color), `mouseOver`; emits `clicked()` |
| `CheckMark` | The look of a check box: `checked`; `partial` is `true` when it stands for several items and only some are chosen; faded with `enabled: false`. The mod handles clicks and keys |
| `Icon` | An icon that fills its own size, 16×16 by default: `source`, `color` (replaces `currentColor` in an SVG, `Cerdr.theme.icon` by default), `relativeTo` (for your own controls: a relative `source` starts from the file this element is written in), `ready` (the picture has been read). Other pictures are shown as they are |
| `ChoiceRow` | Choose one of several, in a row: `options` (each with `value` and `text`), `value` (the current one). Emits `chosen(value)` when the user picks another; the mod changes `value` |
| `InputField` | A single-line input field: `text`, `hint` (shown when empty), `line` and `lineWidth` (border, none by default), `padding`, `selectAll()`; emits `accepted()` on Enter. Can be used directly as `focusItem`. Handle the up and down keys, Tab and Esc with `Keys`. `input` is the `TextInput` in it |
| `PopupBox` | A popup box: what is behind it is darkened, the box is in the middle, the elements in it go from top to bottom, and the height follows them. `boxWidth`, `padding`, `verticalPadding`, `spacing`, `shade` (the color behind). With `inCorner: true` it is at the top right and nothing is darkened, for lists. Clicks emit `pressedInside()` (on an empty part of the box) or `pressedOutside()`. The interface behind it does not receive the mouse; set `visible: false` when it is not used |
| `PopupMenu` | Context menus and drop-down lists. Put it at the top of your mod and let it fill the mod. Open a context menu with `open(element, position, items)`, the position being relative to the element; each item has `text` and `run`. Open a drop-down list with `openBelow(button, items)`, below the button; each item also has `checked`: whether it is the current one. It scrolls if it does not fit, and is shown outside the panel if it is wider than the panel. It closes when an item is chosen, on a click elsewhere, on Esc or on going to another panel |
| `AgentRow` | An item of the agent list; `agent` is the one to show. It has the name, what it waits for and for how long; a click goes to it, and ✕ closes its panel. `name` is the name of the part in your mod. `placed` shows the workspace, the model, its effort level and how much of the context is used (on by default; the effort level is left out if there is no room). `grouped`: a title above already gives the state. `pictures`: pictures in front, simply the `options` of the mod, with `resting`, `working`, `blocked` (a set of pictures each, see `mod.json` of `workspaces`) and `figureSize` (height). `lit`: its workspace is being shown; set it to `false` if it should not be highlighted. A right click emits `menuRequested(position, items)`, to be passed to `PopupMenu`. When it is less than 64 pixels wide it only shows the picture or the number of its workspace, with a dot for the state; the `SideNote` given as `note` then says which one it is |
| `SideNote` | A note beside a very narrow list, shown outside the panel. Write it last in your mod. With `below` set to `true` it is shown below the item, for example for a row of buttons. Each item has a property `says` with `title`, `detail`, `state`, `color` (of the state) and `text`, all optional; call `point(item, whether it is on it)` when the mouse enters or leaves an item. `rename(item, current name, action)` renames it there; Enter calls the last argument with the new name. `close()` hides it |
| `ScrollMark` | A scroll bar that shows which part is visible. `area` is the `Flickable` or `ListView` that scrolls; write it next to that, not inside. Not shown if the content is not long enough |
| `StateWords` | An invisible element that turns a `status` into text and color: `name` (such as "Needs permission"), `elapsed` (such as "2 min", empty when not needed), `color` (transparent when it neither needs the user nor works) |
| `NameEdit` | An input field for renaming that covers the original text `over`, normally hidden. `open(current name)` opens it; Enter emits `renamed(name)` |
| `WorktreeList` | Lists worktrees for the user to choose from: `items` (the `worktrees` from `Cerdr.worktrees.list`), `chosen` (the selected ones; by default those that can be deleted without losing anything), `detailed` (also shows the path and "Open", which emits `opened(worktree)`), `maximumHeight`. Handle keys with `move(±1)` and `toggle(current)` |
| `NoticeBar` | A note above the content that takes no space when its text is empty: `text`, `choices` (what the user can do, each with `text` and `action`; the first is the default and the last does nothing). In a narrow panel the buttons go below the text. With the keyboard focus, choose with the left and right keys and Enter |
| `WebPage` | Shows a web page of the mod, see below |

```qml
PopupBox {
    anchors.fill: parent
    spacing: 12
    onPressedOutside: root.close()
    InputField { id: name; width: parent.width; hint: "Name"; onAccepted: root.save(text) }
    TextButton { text: "Save"; primary: true; enabled: name.text !== ""; onClicked: root.save(name.text) }
}
```

```qml
Rectangle {
    id: row
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: at => menu.open(row, at.position, [{ text: "Delete", run: () => root.remove() }])
    }
}
PopupMenu { id: menu; anchors.fill: parent }  // written last, so that it covers the rest
```

### Web pages

What is awkward in QML, such as a code editor, can be written as a web page and shown with `WebPage`; for an example see [editor](https://github.com/liwei-cpp/cerdr-mods/blob/main/mods/editor). It needs the QML module of Qt WebEngine. Each page uses tens to hundreds of MB of memory, so it is started only when first seen, released after being out of sight for 5 minutes, and loaded again when it is next seen. If the process of a page ends unexpectedly, the window is not affected, and the page is loaded again too.

```qml
WebPage {
    id: web
    anchors.fill: parent
    page: Qt.resolvedUrl("page.html")
    host: backend
    onRestarted: tell("show", root.text)  // the page is empty; give it the content again
    Component.onCompleted: tell("show", root.text)
}
QtObject { id: backend; function chosen(line) { root.go(line) } }
```

```html
<script src="qrc:///qtwebchannel/qwebchannel.js"></script>
<script>
let host, cerdr
const page = { show(text) { document.body.textContent = text } }  // called by tell
new QWebChannel(qt.webChannelTransport, c => { ({ host, cerdr } = c.objects); cerdr.ready() })
</script>
```

- `tell(name, values…)`: calls a function of `page` in the page. Until the page is ready (`cerdr.ready()`), calls are kept and then run in order.
- `host`: the page can call its functions, for example `host.chosen(3)`.
- `ready`: the page is ready. `broken`: it has ended unexpectedly more than 3 times and is no longer loaded again.
- Signals: `restarted()`: loaded again after being released or ending unexpectedly. `failed(message)`: an error the page reported with `cerdr.failed(message)`.
- `find()`: searches in the page, with an input field at the top right; `endFind()` closes it. The page can call `cerdr.find()` on Ctrl+F.
- `keep`: if `true`, the page is not released when out of sight, for example because it has unsaved content. `releaseAfter`: after how many milliseconds out of sight it is released.
- `clipboard`: if `true`, scripts in the page can read and write the clipboard.
- Only this page is shown; files dragged into it and links cannot replace it. Addresses that open in a new window (`target="_blank"`) go to the trigger rule `click.url`.
- `view`: the `WebEngineView` of Qt inside, empty until it has been started.
- The theme is available as CSS variables with the names of `Cerdr.theme`, from the start and following every change: `color: var(--text)`, `font: var(--fontSize) var(--font)`, `var(--terminalFont)`, `var(--terminalFontSize)`; `--dark` is 1 or 0. Colors are written as `#rrggbb` or `#rrggbbaa`. If a script has to know that the theme changed, use the event `cerdrstyle` of `window`.
- Where a page draws nothing, it has the color of `background`, always opaque.

### Showing Markdown

cerdr provides a part that shows Markdown, including tables, colored code, flowcharts (`mermaid`) and local images. Pages can use it directly:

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

- `new MarkdownView(element, open, find)`: shows it in `element`, which does the scrolling. When the user clicks a link, `open({ url })` or `open({ path, line })` is called, but not for jumps within the document; on Ctrl+F, `find()` is called.
- `show(text, folder, base)`: shows a text. `folder` is the folder of the document, used to find links; `base` is its address (`fileUrl(folder + "/")`), used to find images. Call it again when the content changes: parts that have not changed are not redrawn, and the position stays the same.
- `topLine()`: which line of the source is shown at the top; it can be a fraction. `scrollTo(line, margin)`: puts this line at the top, or `margin` pixels below it.
- The document may have been written by someone else: HTML in it cannot run scripts, and images from the internet become links. The page should also have a `Content-Security-Policy` as above, not use the internet, and keep its own scripts in a separate file.

## Translation

Write your mod in the language you are used to, then add translations for others. Without a translation the original text is shown, and nothing breaks.

- In QML and its JS, write text for people as `qsTr("…")`. Fill in the changing parts with `.arg()` and do not join pieces, since the word order differs between languages: `qsTr("%1 left").arg(n)`.
- Translations go in `i18n/zh.json` in the folder of the mod; the file name is the code of the language:

```json
{ "%1 left": "还有 %1 个", "My mod": "我的 mod" }
```

- `title`, `description` and the descriptions of options in `mod.json` are looked up in this file too; there is nothing else to write. For a complete example see [pdf-reader](https://github.com/liwei-cpp/cerdr-mods/blob/main/mods/pdf-reader).
- Pages in `WebPage` have `qsTr` as well, but without `arg`; write `qsTr("Cannot find %1").replace("%1", () => name)`.
- The translations of all mods are looked up together, the bundled ones first. If yours should differ from a bundled one, give the `id` of your mod as the second argument, and only your own file is used: `qsTr("Open", "my-mod")`.
- The order is: the user's language, English, the original text. For users of Chinese, English is skipped and the original is shown directly, so if your mod is not written in Chinese, you may want to add `i18n/zh.json`.

The function descriptions given to Claude Code are always the original text, never a translation, because that is what the user agreed to. If you share functions, it is best to write the original in English and add your own language as a translation.

The names of functions and layouts are translated in the same way: in `functions/i18n/en.json` and `layouts/i18n/en.json`, or, if a layout is a folder, in its own `i18n` folder.

## Title bars

When a workspace has two or more panels, each has a title bar for switching to another mod, maximizing, dragging and closing. So a mod needs no title or close button of its own, but its `title` should describe the content. A single panel has none, unless it can be switched to another mod.

A mod that provides `panel.bar` with the `scope` `panel` replaces the bundled title bar, with one for each panel; for an example see [panel-bar](../../mods/panel-bar). Its height is the `implicitHeight` of the root element.

- `target` (a member of `Panel`): the panel the title bar belongs to, with `title`, `icon` (empty if there is none; the title bar should show it in front of the title), `function`, `mod`, `asks`, `switchable` (it can be switched to another mod), `active` (the user is using it) and `maximized` (can be changed; fills the whole workspace for the time being).
- `target.file`: the file open in it, empty if there is none. If there is one, the title bar should have buttons that call `target.copyFile()` (copies the full path) and `target.showFile()` (shows it in the file manager).
- `target.tabs`: when arranged as tabs, all panels in the same place, including `target` itself; otherwise empty. The title bar has to list them all and use their `show()` to switch and `close()` to close, or the user cannot see the ones behind. Those with `urgency` greater than 0 should be marked.
- Users can drag a panel elsewhere by its title bar; cerdr handles this. If there are several tabs on it, define a function `panelAt(x, y)` that returns the panel at that position; without it, `target` is used.
- `target.use(mod)`: switches to another mod. `target.close()`: closes it. Both ask the user first if needed.
- `Cerdr.pin(function, mod)`: always use this mod from now on; an empty `mod` undoes it.

## When something goes wrong

- On an error, the file and line are shown at the bottom of the window, and the last working version stays in use. If there never was one, the next mod that can provide the function is used.
- JS that runs for more than 2 seconds without a break is interrupted, and the bottom of the window says which mod it was. If it happens again within a minute, the mod is disabled. Put slow work in C++, or do it in steps with `Qt.callLater`.
- If the window quits unexpectedly within 10 seconds after a mod was loaded, twice in a row, the mod is disabled and the window opens as usual.
- If no other mod can take over, the panel says why. Changing any file of the mod loads it again; if there is nothing to change, click "Reload" there.

## Letting others install it

Put the folder of the mod or layout into a git repository. Others enter the address of the repository in "Install and update" (opened from the settings window) and tick what they want.

- A folder with a `mod.json` or `layout.json` is a mod or layout. It can be at the top of the repository or up to three levels down, so one repository can hold several. A layout is named after its folder, or after the repository when it is at the top.
- The list shows `title` and `description`, so make clear what it does.
- Only the files are fetched and nothing in them is run, so anything that has to be built or downloaded must be in the repository too.
- To release a version, create a version tag, for example `git tag v0.1.0`, and push it with `git push origin v0.1.0`. There is nothing to package. By default others install the tag with the highest number, the stable version, and are offered an update only when there is a newer tag; those who want to try new things can choose "Latest" and follow the default branch. If a repository has no version tags, everyone follows the default branch. Tags are written `v1.2.3` or `v1.2`; those with a suffix, such as `v1.0.0-beta`, do not count.
- Only its own folder is compared: others see an update when something in this folder has changed.
- The version before an update is kept and can be switched back to, so a new version must be able to read what the old one saved, and ideally the other way round.

## Interface version

Mods and layouts depend on what this guide describes: the fields you can write, the `Cerdr` module, the controls, the look of the parts and the bundled functions. Together they are the interface. It has its own version, now `1.0`, which has nothing to do with the version of cerdr:

- When something is only added, the second number goes up. What is written for `1.0` keeps working in `1.1`.
- When something is removed or changed, the first number goes up. What is written for `1.x` does not work in `2.0` until it is changed.

In `cerdr`, give the version you write for, which is also the lowest one needed. If you only use what is in `1.0`, write `"1.0"`, so that it also works in older versions of cerdr. If it is left out, it counts as `1.0`.

If the versions do not match, cerdr does not use the mod or layout, and says at the bottom of the window which side to update. The next mod that provides the same function takes over; for a layout, the previous one stays in use, or the default one is used. Mods that do not match are not installed from a git repository.

## Notes

- Panels that open temporarily and cover the workspace, such as the one for `workspace.new`, have a transparent background. They have to draw their own background and catch clicks, usually with `PopupBox`.
- Import only `Cerdr` and the [modules of Qt you can use](#modules-of-qt-you-can-use), not `Cerdr.Shell`. Use the colors and fonts of `Cerdr.theme`. For bold text write `font.weight: Font.DemiBold`; with `font.bold`, Chinese characters are smeared in some fonts.
- When a Repeater or ListView uses `Cerdr.workspaces` directly, adding or removing an item does not rebuild the others; with `.order`, a change of order rebuilds all of them.
- `cerdr --safe` only loads the bundled mods.
- The result of `Cerdr.call` is not available yet.
