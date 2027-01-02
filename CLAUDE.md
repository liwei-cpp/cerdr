# cerdr

用 C++ 写的桌面工具，用来管理多个编程 agent。自用，优先考虑快和简单。

先读：`docs/roadmap.md`（顺序和进度）、`docs/architecture.md`（程序划分和约束）、`docs/mod-design.md`（功能、mod、layout）、`docs/workspaces.md`（工作区、agent 列表、重启后恢复、worktree）、`docs/protocol.md`（协议）。`docs/translation.md`（界面的语言）。编写 mod 和 layout 看 `docs/writing-mods.md`，英文的在 `docs/en`，修改时两份一起改，测试会逐段对照。

## 构建和测试

```sh
scripts/setup.sh                      # 首次：在本目录内准备 Zig、libghostty-vt 和显示 Markdown 的库
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build -j4 --output-on-failure
build/bin/cerdr                       # 打开窗口
```

- 用 `CERDR_DIR`、`CERDR_CONFIG_DIR`、`CERDR_STATE_DIR` 三个环境变量指向临时目录来隔离，避免影响用户正在使用的后台程序和设置。不要对默认目录运行 `cerdr stop`。同时把 `CLAUDE_CONFIG_DIR` 指向临时目录，不能改动用户真正的 `~/.claude`。
- 编辑器、语言支持、按名称打开文件、笔记和 PDF 阅读器在另一个仓库 `cerdr-mods`（本机是 `~/cerdr-mods`），它们的测试用这里的公共部分编译：`cmake -S . -B build -DCERDR_MODS=<它的目录>`，测试名以 `mods_` 开头。带图片的 layout 在 `cerdr-layouts`（本机是 `~/cerdr-layouts`），那里的 `scripts/check.py` 用发布的 cerdr 检查它们。修改公开接口、`WebPage`、`documents`、`languages` 这些它们用到的内容以后，两边的测试都要运行。
- 窗口测试有两组：`window-` 用软件绘制，`gpu-` 用显卡绘制，没有显卡时建立构建目录要加上 `-DCERDR_VIRTUAL_DISPLAY=ON`，并安装 Xvfb。检查内存：`cmake -S . -B build-memory -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCERDR_MEMORY_CHECK=ON`，编译以后运行 `scripts/memory_check.py build-memory`。这些远程都会运行，本机只需要运行与改动有关的。
- 不直接推送 `main`：从 `main` 建分支，改好以后推送分支并建 PR，检查通过后由用户合入。推送、建 PR 和打标签之前先得到用户同意。
- 窗口测试不显示窗口。设置 `CERDR_SHOTS=<目录>` 保存截图；再设置 `CERDR_TEST_COMMAND=claude`、`CERDR_TEST_WAIT=6000`，运行 `terminal_test otherProgram`，可以查看其它程序的界面。

## 代码

| 目录 | 内容 |
|---|---|
| `src/common` | 协议常量、地址、路径、启动 server，`process` 查看一个程序在哪个终端里，`git_place` 一个目录在 git 仓库中的位置，`language` 界面用哪种语言，`say` 把后台程序和命令行的文字换成译文 |
| `src/server` | 后台主控程序。`server` 只负责组装；`hub` 分派请求和事件，`connection` 消息收发；`terminals` 全部终端，`session` 一个终端，`pty` 进程，`terminal` 终端内容，`status` agent 状态；`files` 用工作线程读取所属的项目和 git 分支；`machines` 转发到其它机器；`catalog` 登记 mod、功能、layout、触发规则和设置（`catalog_data` 读到的内容，`catalog_files` 读取和检查文件，`config_reader` 其中共同的部分，`layout_files` 修改一项设置和另存 layout，`layout_options` layout 的参数，按它们选好内容，`config_fields` 用户和 mod 能写的全部字段，`interface_version` 接口的版本，mod 和 layout 能不能用，`themes` 推算主题中没有写的颜色，各个 mod 现在的图标、选项和部件由 `style_files` 决定，`choices` 用户的选择，以及由哪个 mod 提供功能的规则，`arrangement` 面板怎样摆放的规则）；`workspaces` 全部工作区和其中面板的操作（`workspace` 一个工作区的内容，怎样保存和读回）；`calls` 功能调用，`fields` 按定义检查输入和输出；`commands` 替 mod 运行命令，`languages` 运行语言服务器、传送消息（`child` 是启动这些程序时共同的部分）；`documents` 替 mod 读写文本文件，查看文件有没有变化，路径是文件还是目录，mod 自己的文件放在哪里（`image_files` 保存粘贴的图片）；`worktrees` 新建、列出和删除 git worktree（`worktree_job` 新建，`worktree_clean` 列出和删除）；`installs` 安装、更新、退回和卸载 mod 与 layout（`package_job`）；`styles` 准备请 AI 做样式时用的说明，收起和换回样式；`job` 在单独的进程中做这两种很慢的工作，其中 `git_run` 运行 git；`agent_guide` 供 Claude Code 阅读的说明；`claude_hook` 终端里加载哪些 Claude Code 的插件和“写入之前确认”的开关；`restore` 重启后恢复工作区，`resume` 程序说明的恢复命令；`crashes` 停用使窗口反复崩溃的 mod；`sounds` agent 做完或者需要用户时播放声音；`background` 工作线程，`text_file` 读写整个文件 |
| `src/cli` | `cerdr` 命令，`functions` 是供 agent 使用的部分，`agent` 另开一个 Claude Code，`hook` 由 Claude Code 在会话开始、子 agent 开始、修改文件之前、工具运行完和一轮结束时运行 |
| `src/window/api` | QML 模块 `Cerdr`，mod 能使用的全部内容：`cerdr_api` 入口，`panel` mod 的根元素，`status` 面板的状态，`workspaces`（工作区的名字和次序也在这里决定）、`agents` 哪些面板算 agent、怎样排列，`terminals`、`worktrees`，`theme` 颜色和字体，`look` 样式为一个部件写明的样子，`Part`、`PartText` 照着画（`PartLayers` 是渐变、图片和阴影），`ListRow` 列表中的一项，`icon` 随主题变色的图标，`TextButton`、`IconButton`、`CheckMark`、`ChoiceRow`、`InputField`、`NameEdit`、`PopupBox`、`PopupMenu`、`SideNote`、`ScrollMark`、`WorktreeList`、`AgentRow`、`NoticeBar` 常用的控件，`Outside` 显示在面板外面的内容（菜单和 `SideNote`），键盘在其中时窗口当作仍在它的面板里，`WebPage` 在 mod 里显示它自己的网页，主题写成其中的 CSS 变量，`WebFind` 在其中查找，`show_file` 在系统的文件管理器中显示一个文件，`StateWords` 一个状态怎样写、用什么颜色，`terminal_view` 显示一个终端并处理输入，`terminal_painter` 绘制，`links` 找出文字中的网址和路径，`path_kinds` 向后台查看这些路径是文件、目录还是不存在，`file_watch` 面板打开的文件有没有变化，`language_servers` 面板启动的语言服务器，`translator` 把 `qsTr` 和 `tr` 的文字换成译文，`callback` 把结果交给 mod 的回调，`clipboard_image` 剪贴板里的图片，`compare` 比较两段文字，`agent_guide` 供 agent 阅读的说明，`edit_confirm` “写入之前确认”的开关，`styles` 各个 mod 的样式；`watchdog` 中断没有响应的 JS，`server_link` 连接和 `catalog` 不提供给 mod |
| `src/window/shell` | QML 模块 `Cerdr.Shell`，窗口框架：`Main` 焦点、cerdr 自己的操作和提示，`PanelArea` 摆放面板，`PanelSlot` 一个面板、它的底色、边框、圆角、标题栏和画在上层的效果，`Backdrop` 面板后面的图片，`DialogBox` 窗口自己的对话框，`Question` 关闭前请用户确认，`MissingMods` 询问要不要安装 layout 缺少的 mod，`Packages` 安装和更新 mod 与 layout，`Disconnected` 断开后重新连接，`Unusable` 面板里没有能用的 mod，`panel_host` 加载 mod，`plugins` mod 的 C++ 部分，`pointer_watch` 鼠标在窗口里移动，键盘跟着它时使用 |
| `mods`、`functions`、`layouts`、`themes`、`sounds`、`triggers.json`、`controls.json` | 自带的 mod、功能、layout、主题、声音（由 `scripts/make_sounds.py` 生成）、触发规则（包括全部快捷键）和公用控件的部件，构建时复制到 `build/share/cerdr` |
| `i18n` | 窗口自己的译文，`i18n/programs` 是后台程序和命令行的，`mods/*/i18n`、`functions/i18n`、`layouts/i18n` 是其余的；构建时一起复制 |
| `web` | 网页中公用的部分：`markdown.js` 和 `markdown.css` 显示 Markdown 和流程图，任何 mod 的网页都能使用。构建时与 `scripts/setup.sh` 下载的库合成一个文件，编译进窗口程序，网址是 `qrc:///cerdr/markdown.js` |
| `guides` | cerdr 写给 agent 的说明，`skill.md` 登记给 Claude Code，`style.md` 是做样式的规则，`en` 中是英文的，修改时两份一起改；构建时复制到 `build/share/cerdr` |
| `.github`、`scripts/release`、`scripts/memory_check.py` | 远程的检查和发布，见 `docs/mod-design.md` 第 9 节。`memory_check.py` 检查内存，`package.py` 打包，`check.py` 解开后真的打开窗口，`check_in.sh` 在一个发行版的容器里运行它，`actions/build` 是几个流水线共同的编译步骤。步骤写在脚本里，流水线只调用。新的动态库要在 `package.py` 中决定带不带上 |
| `integrations` | 只在 cerdr 的终端里加载的 Claude Code 插件，其中的 hook 运行 `cerdr hook`：`claude-code` 写入之前确认，`claude-code-session` 报告会话编号，重启后用来恢复，以及子 agent 使用的 git worktree、使用的模型、思考强度和上下文用了多少。`en` 中是英文的，除了文字以外要相同 |
| `examples/mods`、`examples/layouts` | 示例 mod 和 layout，由窗口测试检查能否使用 |

## 必须遵守

- 模块的划分和依赖方向见 `docs/architecture.md` 第 1 节。增加请求或事件时，在所属模块中向 `hub` 登记，不修改 `hub`。
- server 的主循环不读取用户的目录和文件，它们可能没有响应；使用工作线程，见 `files.cpp`。
- 窗口里看得见的都是 mod（底部提示、关闭前确认、安装 mod 和 layout、断开时和“无法使用”的对话框除外）。mod 只引用 `Cerdr` 和 `scripts/qt-modules.txt` 中 Qt 的模块（发布时按它打包），使用 `Cerdr.theme` 的颜色和字体，图标用 `Icon` 显示，SVG 中的颜色写作 `currentColor`。增加一种颜色时，同时写进 `config_fields.cpp`、`themes.cpp`、`themes/dark.json` 和 `theme.h`，测试会检查是否一致。公开接口有变化时，同时更新 `docs/writing-mods.md`。
- 有名字的部件用 `Part` 和 `PartText` 画，不直接写 `color`、`radius` 和 `border`，否则样式不起作用。部件能写的内容增加时，同时改 `style_files.cpp` 的 `partFields` 和 `look.h`，测试会检查是否一致。
- 面板的底色由 `PanelSlot` 画，mod 用 `Panel` 的 `background` 说明，不自己铺满一层，否则透明时会叠两层。
- 能打开或者提供功能的是 mod；只影响样子的是 layout 的效果（`effect`），不做成 mod。
- 由哪个 mod 提供功能只由 server 的 `choices` 决定，面板怎样摆放只由 `arrangement` 决定，窗口和其它模块不重复这些规则。窗口按切分树计算像素。mod 打不开时，窗口只报告，由后台换成别的。
- `cerdr-server` 和 `cerdr` 不依赖 Qt。
- 给用户看的文字要翻译：QML 和网页中用 `qsTr`，窗口的 C++ 中用 `tr`，后台程序和命令行中用 `say("没有安装 {}", id)`（写在表里的用 `later`，见 `say.h`）。写成一整句，变化的部分填进去，不用 `+` 拼接。增加或修改时，同时改所属目录的 `i18n/en.json`，`tests/translation_check.py` 会检查。测试固定用中文界面。
- 终端地址总是带机器名（`TermAddr`）。
- 窗口只通过协议做事，不直接读写项目文件或启动命令；启动本机 server 和读取自己的设置除外。
- `mod.json`、layout、`settings.json`、触发规则和功能定义增加字段时，在 `config_fields.cpp` 的表中加一项，否则会当成写错的。改名时同时写进 `kRenamed`。mod 使用的异步操作都用 `giveResult` 调用回调，操作某个面板、工作区或终端的写成它自己的方法。
- 接口（`docs/writing-mods.md` 写明的）只增加，不改变已有的，别人的 mod 和 layout 依靠它。发布以后增加内容时，`interface_version.h` 的小号加一；必须去掉或者改变时大号加一。`tests/interface_check.py` 与上一次发布时比较，`tests/interface.txt` 只在发布时用 `--write` 更新。
- 后台程序增加窗口必需的能力时，在 `connection.cpp` 的 `caps` 中加一项，并在 `server_link.cpp` 中检查，否则新窗口连上旧的后台程序会出现奇怪的现象。
- 协议有变化时，同时更新 `docs/protocol.md` 和协议测试（`tests/protocol_test.py`，公共部分在 `protocol_lab.py`；新的主题另建文件，并在 `CMakeLists.txt` 中登记）。测试要在 `local` 和 `remote` 两种方式下都通过。
- `cerdr hook` 在用户每次修改文件时运行：除了用户的回答，任何问题都不能输出内容或报错，要让 Claude Code 照常询问。不在 cerdr 里时，Claude Code 的表现要与没有安装 cerdr 完全相同，不改动用户的设置。修改后用真正的 Claude Code 检查一次。
- 工作区只由 `restore` 写入文件，而且总是写几秒以前的样子：关机时各个程序先后结束，照当时的样子写入会丢失要恢复的内容。工作区或面板增加要保存的内容时，在 `workspace.cpp` 的 `workspaceFields` 或 `panelFields` 中加一项，保存和读回都由它决定。以后增加的用 `later`：用户现有的文件里没有这一项，不能因此丢掉整个工作区。
- 其它机器只能发来应答和 `fromMachine` 中列出的事件，不能让本机执行任何操作。

## 已知的坑

- 窗口程序和测试都用 `Application`（`watchdog.h`）代替 `QGuiApplication`，否则死循环的 JS 不会被中断。C++ 调用 mod 的 JS 时，用 `Watchdog::Turn` 说明是哪个面板。
- Qt 找不到一个 QML 模块时会一直记住，`clearComponentCache` 也没有用，因此加载之前先检查文件是否存在。
- `QFontDatabase::systemFont(FixedFont)` 在这台机器上返回的字体并不等宽，应使用 `monospace`。
- 加粗用 `Font.DemiBold`，不用 `Bold`：对可变字体（例如这台机器上的中文字体），Qt 选用真正的粗体后还会再描粗一遍，汉字会糊成一团。
- 引号、圆点等在中文字体里有两格宽，而终端只给一格，由 `fitFor` 移动或缩小。测试 `glyphsStayInCells` 检查旁边的字没有被盖住。
- 不能写 `for (… : j.value("x", Json::object()).items())` 或者 `for (… : request(…)["x"])`：循环时临时的对象已经释放。GCC 15 起才会延长它的寿命，本机的 GCC 16 不出错，用 GCC 14 编译（远程的检查和发布）时后台程序会崩溃。先存进变量。
- 绘制文字时重复使用 `QFont` 对象，颜色用 `QSGTextNode::setColor`。每次新建字体或使用排版格式会慢 3 倍以上。
- 用户的 shell 启动时会运行别的程序（例如 fastfetch），它们可能读走输入、改变终端的状态。替用户输入命令要用 `Session::typeFirst`；测试恢复用 `protocol_lab.py` 的 `Lab`，其中的 shell 有这样的启动脚本。
- 终端里的路径要等后台查看以后才能点，测试中用 `clickLink` 点击；文件要真的存在。
- 不显示窗口时 Qt 会悄悄改用软件绘制，与用户平时用的显卡绘制不同。要用显卡测试时设置 `QT_QUICK_BACKEND=rhi`，再设置 `QTWEBENGINE_CHROMIUM_FLAGS=--disable-gpu`，否则网页内核会崩溃（只在不显示窗口时）；用 `QSG_INFO=1` 确认输出中有 `Creating QRhi`。界面有变化时两种都要通过。显卡绘制的细笔画边缘是渐变的，不能查找完全相同的颜色。
- 不显示窗口、用显卡绘制并且电脑很忙时，偶尔整个窗口截到的是显存里残留的内容，大部分透明，或者全黑。测试打开窗口后用 `checkPicture` 检查；检查颜色的测试莫名失败时，先看截图是不是真的画面。
- 测试中假的 `claude` 只能换成别的内容，不能删掉，否则会运行 `PATH` 里用户真正的 Claude Code。
- 远程和安装包用的是 Ubuntu 24.04 的 libuv 1.48，本机的新得多，有的错误只在远程出现（例如 `server.cpp` 的 `initLoop` 避开的那个）。远程失败而本机怎么也不出现时，编译一份 1.48，用 `LD_PRELOAD` 载入再试。
- 显示器不知道测试中模拟的按键：需要直接查询 Ctrl 有没有按着时，用 `TerminalView::heldModifiers`，不用 `queryKeyboardModifiers`，否则没有显卡时（Xvfb）的测试会失败。
- Zig 默认按编译的这台机器的 CPU 优化，拿到别的电脑上会因为没有那些指令而崩溃（`SIGILL`）。`scripts/setup.sh` 里写了 `-Dcpu=baseline`，改动编译参数时要留着。
- 只编译一个测试（`--target agents_test`）时不会复制 `mods`、`layouts` 等，测试用的还是旧的界面；同时写上 `cerdr-server`，或者编译全部。
- 测试输入要等上一条命令结束，否则提前输入的字符会混入画面。
- 光标在底部时进入过全屏程序（例如 vim）的终端，以后清屏再变小时，上面的内容会滚进历史，而不是先去掉下面的空行。这是终端库的行为：它一直保留进入时的光标位置。测试中用过全屏程序后，用 `printf '\033c'` 完全重置。
- 测量速度时确认确实重新绘制过（`paintCount`），并且没有其它测试同时运行，否则会慢一倍以上。使用电池时也会慢几倍，要与旧版本在相同条件下比较。
- 场景图中的容器节点要用 `QSGTransformNode`；普通 `QSGNode` 显示之后再加入的内容会丢失位置，画到窗口左上角。截图时留意左上角有没有多余的内容。
- 可以滚动的列表里，嵌套的 `TapHandler` 用 `ReleaseWithinBounds` 时点击会被取消，行内的小按钮用 `MouseArea`。界面上能点的，测试要用鼠标真的点一次，不能直接发信号代替。
- `TapHandler` 不会挡住点击，被它盖住的界面里的 `TapHandler` 同样会收到。盖在别的界面上面的，用 `MouseArea` 接住点击和滚动。
- 写在 `PanelArea` 里面的元素显示在各个面板的下面；要盖住面板时设置 `parent`。看不看得见不能只查 `visible`，要检查画面上的颜色。
- 盖住别的元素的 `MouseArea` 不用时要设 `visible: false`。只设 `enabled: false` 时，下面的鼠标样式全都不起作用。测试鼠标样式要看 `win_->cursor()`，不是元素自己的 `cursor()`。
- 只设 `enabled: false` 的界面仍会收到“鼠标经过”，而且 Qt 只告诉最上面的一个，下面的就不知道鼠标在上面。layout 的效果因此放在高度为 0、`clip` 为真的元素里，见 `PanelHost::cover`。
- Qt 从 JSON 取得文字时会丢掉开头的 BOM，因此由后台的 `documents` 去掉和补上。
- 只要建立了 `WebEngineView`，没有内容也会启动网页进程，占用一百多 MB。mod 用 `WebPage`，它在看见时才建立。
- 网页中的查找（`findText`）从选中的地方往后找，而找到的就是选中的；边输入边找时要先取消选中，否则每输入一个字就跳到下一处。
- 网页中写了 `color-scheme: dark` 时，浏览器自己铺一层近黑的底色，盖住 `WebEngineView` 的 `backgroundColor`。
- 网页（Qt WebEngine）里的内容只能异步取得。测试中先等 mod 的 `ready`，再执行 JS；按键和 JS 走不同的路，先发的按键可能后生效，要等文字出现；网页的 `onNavigationRequested` 也会收到第一次载入。
- 网页准备好之前收不到按键。需要按键的 mod 在 `WebPage` 的 `ready` 变成真之前，把 `focusItem` 设为自己的元素，见 `cerdr-mods` 中的 `note`。
- `TextEdit` 第一次放入内容用 `text = …`，它清除撤销的记录；以后用 `remove` 和 `insert`，光标和撤销都还在。
- 测试中点击没有反应时，先看窗口底部有没有错误提示盖住它（`problem()`）。
- 隐藏的 QML 元素仍会保留键盘焦点。焦点归谁由 `Main.qml` 的 `checkFocus` 统一处理。
- 删除 mod 的界面前先删除它的 QQmlContext，否则删除过程中绑定会读到空的 `parent`，输出大量警告。
- 没有显示的窗口不排列其中的界面，因此不能推迟显示窗口，否则 mod 恢复到原来的位置会失败（`cerdr-mods` 的 `mods_pdf_test` 会发现，要多跑几次）。
- 刚建立的界面要到下一帧才排好位置，这之前各项都在同一个地方，测试点击前要等。
- `Text` 的宽度为 0 时不会截断，而是全部画出来。算出来没有地方写时，要同时把 `visible` 设为假。
- QML 的 JS 引擎里，`Set` 和 `Map` 是逐个比较的，2 万项要 3.5 秒。数量多时用 `Object.create(null)`。Node 中没有这个问题，因此速度要用 `/usr/lib64/qt6/bin/qml` 测量；其中 `console.log` 不显示，用 `console.warn`。
- mod 的属性不能叫 `top`、`left`、`state` 等 Qt 元素自带的名字，会没有作用，只在输出中有一行警告。
- 测试也不能打开用户桌面上的程序：`CERDR_TEST_MAIN` 断开了 D-Bus，打开目录和网址用 `QDesktopServices::setUrlHandler` 接住。
- 测试不能真的出声：后台程序用 `PATH` 中的 `pw-play` 播放，测试在最前面放了假的。手工启动测试用的后台程序时，也要这样做，或者在设置中写 `"sounds": false`。
- 测试中途崩溃时，它启动的后台程序会留下，`pgrep -af cerdr-server` 可以看到，要手工停止；不要误以为是停不下来。
- moc 遇到有的 `R"(…)"` 原始字符串会漏掉整个类，链接时报“undefined reference to vtable”，换成普通字符串。
- QTRY_* 每次等待约 50 毫秒，不能用来测量时间。
- 换 mod 或者 mod 重新加载时，新的界面已经打开，旧的才离开。后台按窗口记录谁在看一个终端，因此窗口里最后一个离开时才断开（`Terminals::leave`），否则新的会停在那一刻的画面。
- 重新构建 `build/` 会替换其中的 mod，正开着的窗口随即重新加载它们。用户的窗口开着时，先告诉用户再更新。
- 刚关闭的面板可能还没有删除，`used` 仍指向它；要用 `activeHost()`，不能直接把焦点交给 `used`。
- 列表收回一项或者面板关闭时，元素先脱离 engine，稍后才删除，这期间仍会收到信号。C++ 写的元素在槽中使用 `qmlEngine(this)` 前要检查它是不是空的，见 `PartLook::refresh`。
- 显卡绘制时，拉长的图片会把旁边一像素的颜色混进来，变成很宽的渐变，见 `PartLayers.qml`。软件绘制看不出来。
- QML 的 Repeater 里不要写 `win: win` 这类同名属性，右边取到的是组件自己尚未赋值的属性。组件里有同名的 `id` 时取到的是那个元素，没有报错，属性写成 `root.note`。

`herdr/`、`herdr-core/`、`herdr-app/` 是参考源码，不属于本项目，不要修改。
