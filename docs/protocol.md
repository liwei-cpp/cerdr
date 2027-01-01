# cerdr 协议（版本 1）

窗口、命令行和其它机器都用它与 `cerdr-server` 通信。设计原因见 [architecture.md](architecture.md) 第 3、4 节。

## 基本规则

- 一条可靠的双向字节流，每行一个 JSON 对象，UTF-8 编码。
- 连接后双方先发送 `hello`。不认识的字段和消息类型一律忽略。
- 终端地址写作 `机器/编号`。每个 server 都把自己叫作 `local`，转发时由连接方替换机器名。

```json
{"t":"hello","protocol":1,"role":"window","caps":[]}
```

`role` 是 `window`、`cli` 或 `server`。

## 请求

```json
{"t":"req","id":1,"m":"term.create","p":{"cwd":"/home/me","attach":true}}
{"t":"res","id":1,"ok":{"term":"local/t1"}}
{"t":"res","id":1,"err":{"code":"unknown_term","message":"没有终端 local/t9"}}
```

| 请求 | 参数 | 结果 |
|---|---|---|
| `term.create` | `command` 或 `argv`（都没有时打开用户的 shell）、`cwd`、`name`、`machine`、尺寸、`attach` | 终端信息 |
| `term.list` | `machine` | `terms`：终端信息的数组；`current`：用户最近查看的终端 |
| `term.attach` | `term`、尺寸、`focused` | 终端信息，随后发送完整画面 |
| `term.detach`、`term.close` | `term` | |
| `term.owns` | `term`；`terminal`：一个程序所在的终端，是内核给出的编号 | `owns`：是不是这个终端 |
| `term.resume` | `term`；`pid`：报告的程序，它的控制终端必须是这个；`argv`：重启后用来继续的命令；`file`：这个文件不存在时不能继续；`fresh`：这时改用的命令 | 由终端里的程序说明怎样恢复它，再次报告时替换。程序结束后作废。见 [workspaces.md](workspaces.md)“重启后恢复” |
| `term.agent` | `term`；`pid`：报告的程序，必须是用 `term.resume` 说明过的那个；`model`：使用的模型；`effort`：思考强度，不知道时省略；`used`：上下文里有多少 token，不知道时省略 | 由终端里的 agent 说明，再次报告时替换。程序结束，或者换成另一个程序报告时作废 |
| `term.worktree` | `term`；`terminal`：同 `term.owns`；`path`、`project`：git worktree 和它的主仓库的目录 | 由终端里的程序说明它使用了一个 git worktree，而这个终端没有进入，例如交给子 agent 的。不在这个终端里的程序不能报告 |
| `term.colors` | `terminalText`、`terminalBackground`、`terminalCursor`、`terminalColors`，格式同主题 | 全部终端改用这些颜色，已经显示的内容也一起变化。由后台程序告诉它连接的其它机器：连接时以及主题变化时 |
| `interface.language` | `language`：语言的编号，例如 `en` | 名称、说明和提示改用这种语言，重新读取以后才应答。不是编号时不改变。由后台程序告诉它连接的其它机器：连接时以及窗口换了语言时 |
| `term.rename` | `term`、`name`（为空时恢复显示标题） | 终端信息 |
| `term.copy` | `term` | `text`：选中的文字 |
| `term.read` | `term` | `text`：全部文字，包括历史输出 |
| `server.stop` | | 先保存工作区，下次启动时恢复 |
| `mod.used` | `mod`：用户主动打开的 mod；有 `function` 时表示用户选择由它提供这个功能 | |
| `function.pin` | `function`、`mod`（为空时取消） | 以后总用这个 mod 提供该功能 |
| `mod.loading`、`mod.loaded` | `mod` | 由窗口发出：开始加载和加载完一个用户安装的 mod，不论是否成功 |
| `window.leaving` | | 由窗口发出：正常关闭。没有发出就断开时算作意外退出，加载同一个 mod 后连续两次时停用它 |
| `mod.failed` | `mod`、`revision`、`message`、`function`；`kept`：仍在显示它的上一个版本 | 由窗口发出：打不开一个 mod。`mod`：应当换成哪个，可能为空。文件修改之前不再选它，`kept` 时除外；`message` 列入 `problems` |
| `mod.retry` | `mod` | 用户要求再试一次打不开的或停用的 mod：忘掉失败的记录，用到它的面板换回来并重新加载。再次失败时由窗口报告 |
| `catalog.get` | `safe`：是否只使用自带的内容；`language`：名称、说明和提示用哪种语言，例如 `en`。省略时都不改变 | 见“mod 和 layout”。换了语言时重新读取以后才应答 |
| `workspace.create` | `folder`、`name`、`command` 或 `argv`、`machine`、尺寸、`attach`；后几项用于其中的第一个终端。指定 `mod` 或 `function`（以及 `input`）时以它为主体，不使用 layout，没有终端。指定 `worktree`（`{branch}`，可以为空）时，先用 `worktree.create` 从 `folder` 新建一个，在其中打开；不能新建时返回它的错误，没有新建工作区 | 工作区信息；`note` 同 `worktree.create`，没有要告诉用户的时没有这一项 |
| `worktree.look` | `folder`、`machine` | 目录在 git 仓库中的位置：`repo`（所在的工作目录）、`branch`、`project`（主仓库），不在仓库中时都为空；`changes`：有几处还没有提交的改动。目录不存在时返回错误 `no_folder` |
| `worktree.list` | `folder`、`machine`；或者 `worktrees`：只查看这几个，每一项是 `{path, project}`；`terms`：即将关闭的终端的编号，不包括机器名，其中的程序不算正在使用 | `project`；`worktrees`：项目的全部 worktree，不包括主目录，见下文 |
| `worktree.remove` | `worktrees`：每一项是 `{path, project, discard}`，`discard` 表示用户已经同意丢掉其中的内容；`machine`；`terms` 同上，先等其中的程序结束 | `removed`：已经删除的路径；`note`：需要告诉用户的，例如哪个没有删除、哪个分支留下了，没有时为空 |
| `worktree.missing` | `paths`、`machine` | `missing`：其中已经不在的 worktree |
| `worktree.create` | `folder`、`machine`；`branch`：可以为空，这时自动取名 | 从 `folder` 现在的提交新建一个 git worktree，见 [workspaces.md](workspaces.md)“独立的 worktree”。`path`、`branch`、`project`；`folder`：原来在子目录中时是其中的同一个子目录，否则与 `path` 相同；`note`：已经新建，但 `.worktreeinclude` 中的文件没有全部复制的原因，没有时为空。错误：`no_repo`、`no_commit`、`bad_branch`、`branch_in_use`、`no_folder`、`no_git`、`failed` |
| `workspace.list` | | `workspaces`：工作区信息的数组；`current`：用户最近查看的工作区 |
| `workspace.select` | `workspace` | |
| `workspace.close` | `workspace`；`remove`：一起删除的 worktree，格式同 `worktree.remove` 的 `worktrees`，每一项还有 `machine` | 有 `remove` 时，等其中的程序结束、删除以后才应答，结果同 `worktree.remove` |
| `workspace.worktrees` | `workspace` | `worktrees`：它用过的、还在的 worktree，同 `worktree.list`，每一项还有 `machine`。其中的终端即将关闭，因此里面的程序不算正在使用；`note`：不能查看的原因 |
| `workspace.resize` | `workspace`；`path`：切分树中的一层，依次是各层中的次序，`[]` 是最外层；`sizes`：这一层每一份现在的大小（像素） | 用户拖动了分界线。第一个没有指定大小的仍然占用其余的空间；原来按像素的仍按像素，别的按比例；合计超过 60% 时都按比例。与现在的树不符时返回错误 `bad_request` |
| `layout.resize` | `path`、`sizes`，同上 | 用户拖动了整个窗口的分界线，例如列表的宽度，见 `layout.window` |
| `layout.restore` | `workspace`：也重新摆放这个工作区，可以为空 | 放弃用户的调整，恢复成 layout 写的样子。其它工作区中已经打开的面板不动 |
| `layout.save` | `name` | `layout`：新的名称。把现在的摆放写成 `layouts/<name>.json`，并在 `settings.json` 中改用它；原来的 layout 恢复成没有调整过的样子。名称不能用或已经存在、处于安全模式、无法写入时返回错误 `bad_request`，这时什么都没有改变 |
| `layout.use` | `name` | 在 `settings.json` 中改用另一个 layout，不改动别的内容和注释，立即生效；安全模式下到正常打开时才生效。已经打开的工作区重新摆放，不关闭也不新开面板。没有这个 layout、它不能使用或无法写入时返回错误 `bad_request` |
| `settings.set` | `name`；`value`：为 `null` 时去掉这一项，即恢复默认 | 修改 `settings.json` 中的一项，不改动别的内容和注释，应答时已经生效。只能改 `language`、`focus` 和 `sounds`，后两项只能写固定的几种值；用户写的是具体内容（例如自己的声音文件）时不修改。这些情况，以及文件有错误或无法写入时，返回错误 `bad_request` |
| `layout.set` | `name`：参数；`value`：改成的值，也可以是它的文字形式，省略时换成下一个，只用于开关和几选一 | `value`：现在的值。改变正在使用的 layout 的一个参数，写进 `styles/<layout>/options.json`，与默认相同时去掉；生效以后才应答。没有这个参数、值不能用、处于安全模式或无法写入时返回错误 `bad_request` |
| `layout.reset` | | 正在使用的 layout 的参数全部恢复默认，去掉 `options.json`，生效以后才应答。不影响用户调整过的摆放，那用 `layout.restore`。处于安全模式或无法写入时返回错误 `bad_request` |
| `layout.fold` | `folded` | 收起或者展开工作区列表所在的一列。各个 layout 共用，保存在后台的状态中，重新启动后还在。列表不在旁边单独的一列时，记下来，但是没有作用 |
| `layout.asked` | | 已经问过用户要不要安装正在使用的 layout 缺少的 mod，以后不再询问 |
| `layout.install` | `name`：哪个 layout；`mods`：用户选中的 mod | 用户同意以后，安装其中这个 layout 确实缺少、并且写明了从哪里取得的。`installed`：装好的名称；`failed`：每项有 `mod` 和 `message`。地址只用 layout 中写的 |
| `package.list` | | 用户的设置目录中的 mod 和 layout。`packages`：每项有 `kind`（`mod` 或 `layout`）、`id`、`title`、`description`、`problem`（不能用的原因，没有时省略）；从仓库安装的还有 `from`（地址，可以带 `#目录`）、`commit` 和 `date`，是稳定版时有 `version`（版本标签）；留着上一版时有 `previous`，其中是 `date` 和 `problem` |
| `package.look` | `from`：数组，每项有 `from`（地址）和 `latest`（为真时看默认分支上最新的；省略时看稳定版，也就是最新的版本标签，没有版本标签时同样看分支）；`cached`：只看已经下载的，不联网 | 各个仓库里有什么。`found`：每项同 `package.list`，另有 `state`：`new` 没有安装，`same` 与已经安装的相同，`update` 有更新，`switch` 安装的是稳定版而这里是分支上的，或者反过来，`other` 有同名的，但不是从这里安装的；`failed`：不能取得的，每项有 `from`、`latest` 和 `message`；`sources`：联网时各个仓库的 `from`、`version`（最新的版本标签，没有时为空）和 `branch`（默认分支） |
| `package.install` | `items`：每项有 `kind`、`id`、`from`、`commit` 和 `version`（有时），与 `package.look` 返回的相同 | 用户同意以后，安装或者更新。仓库里已经不是 `commit` 时不安装，因为用户看到的不是它。原来的留作上一版。`installed`：每项有 `kind` 和 `id`；`failed`：另有 `message` |
| `package.swap` | `kind`、`id` | 与上一版对调，再做一次就换回来。没有上一版，或者它不能用时返回错误 `failed` |
| `package.remove` | `kind`、`id` | 卸载，连同上一版。不是从仓库安装的返回错误 `failed`，正在使用的 layout 返回错误 `in_use` |
| `style.start` | `mods`：mod 的名称，公用控件是 `controls`，以下几个请求相同；`fresh`：做新的，现在的先收起来，默认为修改现在的 | 准备请 AI 为正在使用的 layout 做样式，写好给它看的说明，不运行它。`command`、`cwd`：接着由窗口在终端里运行的命令；`message`：其中对 agent 说的话，做过样式的 agent 空闲时，窗口直接对它说这一句，不再打开终端；`job`：说明的文件，命令中有它的名称。只在用户点击时发出 |
| `style.reset` | `mod`；`layout`：默认是正在使用的 | 把用户为这个 layout 选用的样式收起来，恢复原样。没有选用时返回错误 `failed` |
| `style.use` | `mod`、`version`：`earlier` 中的一个 | 换回以前的，现在的收起来 |
| `style.check` | `layout`：默认是正在使用的。做样式的 agent 总是写明，因为用户可能已经切换 | 重新读取文件以后，`layout`；`current`：正在使用的 layout；`folder`：样式写在哪里；`mods`：改过样式的，每项有 `id`、`from`（同 `mods` 的 `style`）、`icon`、`options`（与默认不同的）和 `parts`（为它写明的）；`problems`：样式中写错的地方 |
| `workspace.rename` | `workspace`、`name` | 工作区信息 |
| `panel.open` | `workspace`；`function` 或 `mod`；`input`、尺寸；`sizes`：现有的面板各有多大，例如 `{"p1":{"width":950,"height":686}}`，用来决定怎样排列，见“切分树” | 面板信息。mod 由整个窗口共用时，带有 `"scope":"window"`，`panel` 为空，由窗口自己显示，server 不保存 |
| `panel.close` | `panel` | |
| `panel.move` | `panel`；`to`：另一个面板，为空时是整个工作区；`edge`：放到它的哪一边，`left`、`right`、`top`、`bottom`，或者 `center`（排成标签页，只用于做同一件事的面板）；`try`：只试一试，不改变 | `tree`：放下后的切分树。不能放到那里时返回错误 `bad_request` |
| `panel.restart` | `panel`、尺寸 | 用新的终端重新运行已结束的程序 |
| `panel.save` | `panel`、`mod`（默认为正在显示的）、`state` | 保存 mod 的状态，任意 JSON。每个 mod 各有一份 |
| `panel.use` | `panel`、`mod` | 用户换用另一个 mod 显示面板，输入和等待结果的调用不变，并记为最近选过的。错误：`already_open` 已经在这个工作区中打开；`broken_mod` 打不开，还没有修好 |
| `panel.keep` | `panel`、`on` | 调用结束后面板要不要留着，由窗口按 mod 的 `keepOpen` 发出 |
| `panel.failed` | `panel`、`mod`、`revision`、`message` | 由窗口发出：不能用这个 mod 显示面板。server 换成别的 mod，修好以后再换回来；没有别的可用时，等待结果的调用失败 |
| `command.run` | `argv`、`cwd`（默认为主目录）、`timeout`（毫秒，默认 30 秒，最多 10 分钟）、`machine` | `code`、`out`、`err`、`truncated`。没有标准输入；`out` 和 `err` 合计最多 4 MB，超过时结束命令，`truncated` 为真。超时返回错误 `timeout`。发起的连接断开时结束命令，在其它机器上运行的除外 |
| `language.start` | `file`（绝对路径）、`argv`（语言服务器和参数）、`needs`（文件名的数组，相对于文件所在的目录或者它的上级，可以没有）、`owner`（谁在使用，任意文字）、`forget`（毫秒，默认 1 分钟）、`machine` | `server`：编号；`root`：项目的目录，没有时为空。在项目的根运行，不在项目里时是找到 `needs` 的目录，或者文件所在的目录。`argv` 中的 `{needs}` 换成找到的文件所在的目录。同一个连接、`owner`、目录和 `argv` 只运行一份，编号相同。错误：`not_installed`（没有这个程序）、`not_built`（一个 `needs` 也没有）、`failed` |
| `language.send` | `server`、`message`：一条消息（JSON 的文字，不包括前面的长度）、`machine` | 已经结束时返回错误 `unknown` |
| `language.read` | `server`、`wait`（毫秒，最多 25 秒，这也是默认值）、`machine` | `messages`：上次以后收到的消息，按次序。没有时一直等到有，或者过了 `wait`，这时是空的。它自己结束以后还有 `ended`：`code` 和 `message`（它输出的错误），之后就没有这个编号了。同时只有一个在等，新的代替旧的 |
| `language.stop` | `server`、`machine` | 结束它。发起的连接断开时，或者 `forget` 这么久没有人在读取时也结束；在其它机器上运行的，窗口关闭以后由后者结束 |
| `file.read` | `path`（绝对路径）、`machine` | `text`、`version`、`writable`。错误：`no_file`、`not_text`（不是普通文件，或者不是 UTF-8）、`too_big`（超过 5 MB）、`failed`。文件开头的 BOM 不在 `text` 中，保存时照原来的样子加上 |
| `file.write` | `path`、`text`、`version`（读取时得到的，新建时为空）、`machine` | `version`。现在的内容不是这个版本时不写入，返回错误 `changed`；文件已经不在时是 `gone` |
| `file.remove` | `path`、`version`（没有这个文件时为空）、`machine` | 内容还是这个版本时删除，错误与 `file.write` 相同。在 `mod.folder` 中时，因此空了的目录一起删除，别处的不动 |
| `mod.folder` | `mod`、`folder`（工作区的目录）、`machine` | `folder`：这个 mod 在这个 worktree 中存放自己文件的目录，可能还不存在。不在 git 仓库中时，每个目录一个 |
| `image.save` | `folder`（绝对路径，没有时建立）、`images`：每项有 `type`（扩展名，小写），以及 `data`（内容，base64）或者 `from`（要复制的文件的绝对路径）、`machine` | `paths`：存成的文件，与 `images` 次序相同。文件名是现在的时间，例如 `20261230-101530.png`，已经有同名的加编号，不覆盖。有一个不能保存时全部不留下，错误是 `failed` |
| `file.kinds` | `paths`（绝对路径的数组）、`machine` | `kinds`：依次说明每个路径是 `file`、`folder`，还是空（不存在，或者是管道等别的东西）。符号链接看它指向的 |
| `file.stamps` | `paths`（绝对路径的数组）、`machine` | `stamps`：每个文件一段文字，文件有变化时随之变化，不存在时为空。只看时间、大小和编号，不读取内容。窗口每秒查看一次正在显示的文件 |
| `call.start` | `function`、`input`、`with`（指定 mod）、`term`（发起的终端）、`folder`（没有任何工作区时使用） | `call`：调用编号 |
| `call.wait` | `call` | 结束后才应答，见“功能调用”。可以多次等待 |
| `call.cancel` | `call` | |
| `call.finish`、`call.fail` | `panel`；`output` 或 `message` | 由窗口发出：mod 报告完成，或者无法工作 |
| `confirm.get` | | 见“写入之前确认” |
| `confirm.set` | `on` | 同 `confirm.get`。用户同意后才能发出 |
| `guide.get` | | 见“供 agent 阅读的说明” |
| `guide.answer` | `choice`：`install`、`later`、`never`、`remove`；`revision`：用户看到的内容，省略时不检查 | 同 `guide.get` |

- 尺寸：`cols`、`rows`、`cellWidth`、`cellHeight`（一格的大小，按屏幕上的像素），以及 `scale`（屏幕的缩放比例，默认 1）。其它地方的宽和高都是缩放之前的像素。
- `command` 是一行命令，由用户的 shell 运行，因此能用到其中设置的 `PATH`。`argv` 直接运行。
- `cwd` 可以用 `~` 开头，表示终端所在机器的主目录。
- 新建后要显示的终端应使用 `attach`。分成两次请求时，很快结束的程序可能来不及显示。

### 终端信息

```json
{"term":"local/t1","name":"","title":"修改登录页面","command":"claude","program":"claude","cwd":"/home/me/app","branch":"main","project":"/home/me/app","repo":"/home/me/app",
 "cols":120,"rows":40,
 "status":{"state":"blocked","kind":"permission","message":"approve Bash: rm -rf build","app":"claude-code",
           "title":"","progress":-1,"age":5200},
 "notice":null}
```

- `name` 是用户起的名字，`title` 是程序设置的标题，已去掉开头的转动符号。
- `program` 是前台正在运行的程序的名称，停在命令提示符或者程序已经结束时为 `null`。关闭终端会结束它，因此窗口先询问用户。由前台进程得出，不依赖程序自己的报告；在后台运行的（`&`）不算。
- `cwd` 和 `branch` 是前台程序所在的目录及其 git 分支，每秒检查一次。
- `project` 是所在的 git 仓库的目录：各个 worktree 都算主仓库，子模块是单独的项目；不在仓库中，或者还没有读到时为空。
- `repo` 是工作目录的根，worktree 是它自己的目录；不在仓库中时为空。
- `status` 来自程序自己的报告（OSC 7501），没有报告时为 `null`。cerdr 不根据画面上的文字猜测。
  - `state`：`idle`、`working`、`done`、`blocked`、`error`、`interrupted`。`interrupted` 由 cerdr 给出：上次停止时它没有做完，恢复后还没有继续；用户输入或它重新开始工作后消失。`kind` 说明在等什么：`permission`、`question`、`auth` 或为空。
  - 程序同时报告多件事时，有任何一件在等用户就给出它，否则给出程序自身的状态。
  - 用户看到终端后，`done` 和 `error` 变为 `idle`。程序结束后，状态随之清除。
- `notice`：`{text, age}`，用户还没有看到的通知或响铃（响铃时 `text` 为空）。程序会报告状态时不使用。
- `age` 是经过的毫秒数。各台机器的时钟可能不同，因此不使用时刻。
- `resume`：程序说明的恢复方法 `{argv, file, fresh}`，没有时为 `null`。窗口用不到。
- `agent`：程序用 `term.agent` 说明的 `{model, effort, used}`，不知道时 `model` 和 `effort` 是空字符串，`used` 为 `null`；没有说明时整个为 `null`。
- `exit`：程序已经结束、只保留画面时的退出代码；仍在运行时没有这一项。

用 `command` 或 `argv` 启动的程序出错退出时，画面保留到 `term.close` 为止，供用户查看原因。正常退出、被 Ctrl+C 结束以及普通 shell 退出时，终端直接消失。

### 工作区信息

```json
{"workspace":"w1","name":"","folder":"/home/me/app","project":"","repo":"",
 "panels":[{"panel":"p1","function":"terminal.open","mod":"terminal","input":{"term":"local/t1"},
            "state":null,"call":"","caller":"","asks":"","titled":false,"switchable":false,"confirms":false}],
 "tree":{"panel":"p1"},"adjusted":false,
 "worktrees":[{"machine":"local","path":"/home/me/.local/share/cerdr/worktrees/app/login","project":"/home/me/app"}]}
```

- 工作区和面板属于本机，不转发给其它机器；其中的终端可以在其它机器上。规则见 [workspaces.md](workspaces.md)。
- 终端面板的 `input.term` 是它的终端。终端结束时面板关闭，最后一个面板关闭时工作区关闭。
- 不是由工作区打开的终端，自动得到一个工作区。
- `folder` 是新建时的目录；其中的终端都结束后，`folder`、`project` 和 `repo` 是最后一个终端所在的位置。
- `worktrees` 是这个工作区用过的 git worktree，重启后仍在：从 cerdr 新建的、其中的终端进入过的，以及用 `term.worktree` 说明的；记录新的时，去掉已经不在的。
- `tree` 是怎样摆放这些面板，见下文“切分树”。没有面板时为 `{}`。`adjusted`：用户调整过这个工作区。
- 用户用 `workspace.resize` 和 `panel.move` 所做的调整由 server 保存，以后打开的面板和新建的工作区照此摆放，规则见 [mod-design.md](mod-design.md) 第 5 节“保存在哪里”。
- `requests` 是第几次要求打开它，再次打开时加一，由此能区分没有变化和又打开了一次同样的内容。
- `call` 是正在等待这个面板结果的调用，没有时为空；`caller` 是发起它的终端，不是从终端里发起的为空；`asks` 是请用户做的事，即功能的名称。`titled` 表示上方有标题栏：工作区里有几个面板时都有，只有一个时，能换用别的 mod 的才有；`switchable` 表示打开另一个能做同一件事的 mod 时，由它代替这个面板；`confirms` 表示它代替 agent 在终端里的询问，不是用户打开的。

**worktree**

`worktree.list` 和 `workspace.worktrees` 中的每一项：

```json
{"path":"/home/me/.local/share/cerdr/worktrees/app/login","project":"/home/me/app","branch":"login","by":"cerdr",
 "changes":0,"commits":2,"submodules":0,"users":[],"locked":"","gone":false,"removable":true,"suggested":false}
```

- `by`：由谁新建，`cerdr`、`claude`，不知道时为空。`branch` 没有停在分支上时为空。
- `changes`：有几处还没有提交的改动，包括新的文件。`commits`：有几个提交在别处找不到；可以删除的几个里面的分支不算“别处”，因为它们可能一起删除。`submodules`：子模块里有几个提交还没有推送；每个 worktree 的子模块各有一份，会一起删掉。
- `users`：正在使用它的程序，每一项是 `{name, term}`；`term` 是所在的终端，不在这个 cerdr 里时为空。`locked`：用 `git worktree lock` 锁住的原因；锁的说明里写着是哪个程序（Claude Code 的格式）而它已经结束时，不算锁住。`gone`：目录已经不在，只剩 git 的记录。
- `removable`：没有程序使用，也没有锁住。`suggested`：而且是由 cerdr 或 Claude 新建的，删除后不会丢失内容。
- 删除时，与 worktree 一起新建的分支也删除，它的提交在别处找不到时留下；原来就有的分支总是留下。

**切分树**

```json
{"row":[{"column":[{"panel":"p1"},{"panel":"p3","height":0.35}]},{"panel":"p2","width":760}]}
```

- 每一项是下面之一：`row`（其中的各项左右排列）、`column`（上下排列）、`panel`（一个面板）、`tabs`（几个面板的数组，排成标签页，占同一个地方，显示哪一个由窗口决定）、`content`（只用于整个窗口的布局，显示工作区的地方）。
- `width`、`height` 是希望的大小：大于 1 是像素，否则是所在那一层的比例。只有所在那一层的方向上的起作用；没有写时，`row` 的高度、`column` 的宽度是其中最大的。
- 没有指定大小的平分其余的空间；都指定了时，按比例占满（其中有按比例的时，后台会让它占用其余的空间，因此只有全部按像素时才会这样）。有没有指定大小的面板时，窗口给它留出地方：指定了大小的里有按像素的，它们合计最多占 60%；都按比例的，只保证其余的还能看见（宽 80 或高 28 像素）。
- 相邻两项之间有一条 1 像素的线，前一项的 `line` 为 `false` 时没有。
- `fixed` 为 `true` 的一项宽度固定，它两边的分界线不能拖动，例如收起的列表。`layout.resize` 不改变它。
- 每一层至少有两项。方向相同的两层已经合并成一层，除非内层指定了自己的大小。
- 同一个位置有几个面板时怎样排列，在打开时决定：`panel.open` 的 `sizes` 中有这个位置的全部面板时，按 mod 的 `minimum` 选择左右、上下或标签页；缺少时左右排列。规则见 [mod-design.md](mod-design.md) 第 5 节。
- 怎样切分只由后台决定，窗口只计算像素。

### 功能调用

```json
{"call":"c3","status":"completed","output":{"summary":"很好","comments":[]}}
{"call":"c4","status":"cancelled"}
{"call":"c5","status":"failed","message":"“审阅”有错误：Main.qml 第 3 行：…"}
```

- 每次调用恰好有一个结果。规则见 [mod-design.md](mod-design.md) 第 8 节。结束后仍可以用 `call.wait` 取得，保留最近的 100 个。
- `call.start` 立即检查功能、输入和 mod，不合格时返回错误：`unknown_function`、`bad_input`、`no_provider`、`unsupported`、`broken_mod`（能用的都已经知道打不开或者停用了）。没有错误时总会有结果。
- 功能没有 `output` 时，打开面板就算完成。
- `call.finish` 的 `output` 不符合定义时返回错误 `bad_output`，调用仍在等待。
- 调用在本机进行。其它机器上的终端还不能使用功能。
- 功能定义中有 `"confirm": true` 的调用代替 agent 在终端里的询问：发起的连接断开，或者那个终端里的 agent 已经结束时，结果为 `cancelled`。

### 供 agent 阅读的说明

`guide.get` 的结果和 `guide.changed` 事件内容相同：

- `agent`：名称，目前只有 Claude Code；`available`：是否已经安装；`file`：说明的位置。
- `functions`：适合 agent 使用的功能，每项有 `id`、`title`、`description`（与写进文件的相同：自带的功能是现在的语言，别人写的总是原文）、`mod`（提供它的 mod 的名称）、`approved`（用户已经同意）。
- `ask`：需要询问用户；`installed`：文件存在；`edited`：文件中不是 cerdr 写入的内容。
- `revision`：回答时交回。这期间功能有变化时，`guide.answer` 返回错误 `changed`。

### 写入之前确认

`confirm.get` 的结果和 `confirm.changed` 事件内容相同：

- `agent`：名称，目前只有 Claude Code；`available`：是否已经安装。
- `on`：已经开启；`ask`：用户还没有决定，需要询问。

没有关闭时，新建的终端里有环境变量 `CLAUDE_CODE_PLUGIN_DIRS`，指向随 cerdr 提供的 Claude Code 插件，其中的 hook 运行 `cerdr hook`，由它发起 `edit.confirm`。

### mod 和 layout

`catalog.get` 的结果和 `catalog.changed` 事件内容相同：

- `mods`：`id`、`title`、`description`（没有时为空）、`icon`（绝对路径，没有时为空，已经是 layout 和用户选用的）、`iconRevision`（图标的内容可能有变化时随之变化）、`options`（能调整的选项，内容与 `mod.json` 中相同，另有 `value`：现在的值；是文件时为绝对路径，并有 `revision`）、`parts`（部件的名称 → 样式写明的样子，包括公用控件的，没有写的不在其中；颜色和图片的路径都已经换成能直接使用的，图片另有 `imageRevision`；`hover` 和 `selected` 是这两种状态下的）、`adjustable`（能不能调整样式：能显示图标，或者有选项或部件）、`style`（现在的样式写在哪里，取最优先的一处：`layout`、`user`（用户为这个 layout 选用的）、`settings`，都没有时为空）、`earlier`（用户为这个 layout 用过、已经收起来的，新的在前，最多 12 个，每项有 `version` 和 `icon`）、`main`、`dir`、`scope`、`provides`、`multiple`、`bundled`（自带的）、`openable`（用户能否从工具栏和菜单打开）、`problem`（打不开或者已经停用的原因，能用时为空，窗口不加载这样的 mod）、`plugin`（C++ 部分所在的子目录，没有时为空），以及 `revision` 和 `pluginRevision`，文件或者 C++ 部分有变化时随之变化。
  名称和说明已经换成现在的语言；`texts` 是它的界面用的译文（原文 → 译文），没有时为空。
- `controls`：公用控件，有 `id`（总是 `controls`）、`title`、`parts`、`style`、`earlier`，与 `mods` 中的相同。它的 `parts` 也用于窗口自己的对话框。
- `languages`：语言支持，各项与 `mod.json` 中 `languages` 的相同，另有 `mod`。每种文件（`extensions`，小写）只在优先的那个里面。
- `functions`：功能定义，另有 `providers`：能提供它的 mod，应当优先使用的在前；`pinned`：固定使用的 mod，没有时为空，可能已经卸载。
- `layout`、`settings`：文件的内容，只包括认识的字段，layout 没有写的部分用自带的 `main` 的。没有工具栏的 layout 会补上；`layout.window` 换成整个窗口共用的面板 `panels`，每一项有 `function`、`mod`（由哪个 mod 显示，没有时为空；layout 指定的 mod 没有安装时仍是它的名称）和 `input`，以及切分树 `tree`，其中的面板用在 `panels` 中的次序表示，例如 `"0"`，另有 `side`：工作区列表所在的一列在窗口的哪一边，`left` 或 `right`，不在旁边单独的一列时为空，不能收起；`layout.folded`：用户把它收起了，这时 `tree` 中它的宽度已经是很窄的一条，并带有 `fixed`；`layout.bar` 是显示面板标题栏的 mod，`layout.effects` 是依次画在每个面板上层的效果，都已经去掉不能用的；`layout.unused` 是写了样式、但是没有安装的 mod；`layout.images` 中的 `window` 和 `workspace` 是整个窗口和整个工作区后面的图片，各有 `path`（绝对路径）和 `fit`（`cover`、`contain`、`stretch` 或 `tile`），没有时为空对象；`layout.revision`：它是文件夹时，其中的文件有变化时随之变化；效果也列在 `mods` 中，`scope` 为 `effect`，`id` 是 `<layout>/<文件>`，像 mod 一样加载和报告，但不能打开；`layout.id` 是它的名称，安全模式下为空；`layout.adjusted`：用户调整过，`layout.window` 已经是调整后的；`layout.options`：它的参数，次序与文件中的相同，每项有 `id`、`value`（现在的）、`texts`（`values` 的译文）以及文件中写的 `type`、`default`、`description` 等，其余的内容都已经按现在的值选好，安全模式下为空；`layout.asks`：它缺少 mod，还没有问过用户要不要安装；`settings.newMenu` 总是有内容，不能使用的项已经去掉。
- `layouts`：可以选用的全部 layout，自带的在前，安全模式下只有自带的。每项有 `id`、`title`、`problem`（不能使用的原因，能用时为空）和 `missing`：用到但没有安装的 mod，每项有 `mod`、`from`（从哪里取得，layout 没有写时为空）和 `places`：用在哪里，每项有 `part`（`window`、`workspace`、`panel` 或 `toolbar`）和 `instead`（没有安装时由哪个 mod 代替，是它的 `title`，没有时为空）。
- `theme`：合并并推算以后的主题，有全部的颜色（`#rrggbb` 或 `#rrggbbaa`）、字体，以及面板的间距 `gap` 和圆角 `radius`（像素），窗口直接使用。`dark`：背景是深色的；`terminalCursor` 和 `terminalColors` 可能没有，表示与文字相同和使用终端库自带的。
- `toolbar`：按钮，每项有 `mod`、`function`（layout 按功能指定时）和 `icon`（layout 为这个按钮指定的图标，绝对路径，为空时用 mod 的）。先是 layout 指定的，然后是最近使用的三个。
- `triggers`：合并后的触发规则，每项有 `on`、`call`、`input`、`match`，优先的在前。每个快捷键只有一条。
- `problems`：打不开的 mod，文件中的错误和写错的字段，以及不能播放声音的原因，供用户查看。有错误的文件继续使用上一个可用版本。
- `safe`：是否处于安全模式。

## 输入（没有应答）

都带有 `term`。坐标以格为单位，从 0 开始。`mods`：Shift 1，Ctrl 2，Alt 4，Super 8。

| 消息 | 字段 |
|---|---|
| `term.key` | `key`（名称见 `src/server/key_names.inc`）、`text`、`base`（不按 Shift 时的字符）、`mods`、`action`：`press`、`repeat`、`release` |
| `term.text` | `text`：输入法、听写提交的文字 |
| `term.paste` | `text` |
| `term.mouse` | `action`：`press`、`release`、`move`；`button`、`mods`、`x`、`y` |
| `term.wheel` | `lines`（正数向下）、`mods`、`x`、`y`。由 server 决定是交给程序还是滚动历史输出 |
| `term.scroll` | `lines`（正数向下），或者 `to`：第几行显示在最上面，同画面中 `scroll` 的当前位置 |
| `term.select` | `action`：`start`、`extend`、`all`、`clear`；`kind`：`char`、`word`、`line`；`x`、`y` |
| `term.resize` | 尺寸 |
| `term.focus` | `focused`：用户是否正在看这个终端 |

滚动位置和选取范围属于终端，同时显示它的窗口看到的相同。

## 事件

| 消息 | 内容 |
|---|---|
| `term.screen` | 画面，见下文。只发给接上的窗口 |
| `clipboard.write` | `text`：程序要求写入剪贴板。只发给接上的窗口 |
| `term.info` | 终端信息有变化 |
| `term.bell` | 响铃 |
| `term.worktree` | `path`、`project`：终端里的程序用同名的请求说明的，由工作区记录 |
| `term.exit` | `code`：退出代码，被信号结束时为 128 加信号编号；`kept`：是否保留画面。保留的终端在关闭时会再发送一次，`kept` 为假 |
| `machine.offline` | `machine` |
| `workspace.info` | 工作区信息，新建或有变化时 |
| `workspace.closed` | `workspace` |
| `catalog.changed` | mod、功能、layout 或设置有变化，见上文 |
| `guide.changed` | 供 agent 阅读的说明有变化，见上文 |
| `confirm.changed` | “写入之前确认”的开关有变化，见上文 |

### 画面

```json
{"t":"term.screen","term":"local/t1","full":false,"cols":80,"rows":24,
 "fg":13948116,"bg":1973790,"mouse":false,"scroll":[500,476,24],
 "cursor":{"x":2,"y":1,"visible":true,"style":"block","blink":true},
 "lines":[[0,[[0,1,"red",13395558,-1,1],[4,2,"中文",-1,-1,0]],[0,3]]]}
```

- `full` 为真时先清除已有的画面；否则 `lines` 只含有变化的行。
- 一行是 `[行号, 文字段, 选取范围]`，没有选取时省略第三项。
- 一段文字是 `[起始列, 每个字符占的格数, 文字, 前景色, 背景色, 属性]`。颜色为 `0xRRGGBB`，-1 表示使用默认颜色。属性见 `src/common/protocol.h`。
- `scroll` 是 `[总行数, 当前位置, 显示的行数]`。
- 光标不在画面内时 `cursor` 为 `null`。
- 窗口来不及接收时，server 跳过中间的画面，之后直接发送最新的。
