# cerdr

用 C++ 写的桌面工具，用来管理多个编程 agent。自用，优先考虑快和简单。

先读：`docs/roadmap.md`（顺序和进度）、`docs/architecture.md`（程序划分和约束）、`docs/mod-design.md`（功能、mod、layout）、`docs/protocol.md`（协议）。

## 构建和测试

```sh
scripts/setup.sh                      # 首次：在本目录内准备 Zig 和 libghostty-vt
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build -j4 --output-on-failure
build/bin/cerdr                       # 打开窗口
```

- 用 `CERDR_DIR=<临时目录>` 隔离，避免影响用户正在使用的后台程序。不要对默认目录运行 `cerdr stop`。
- 窗口测试不显示窗口。设置 `CERDR_SHOTS=<目录>` 保存截图；再设置 `CERDR_TEST_COMMAND=claude`、`CERDR_TEST_WAIT=6000`，运行 `window_test otherProgram`，可以查看其它程序的界面。

## 代码

| 目录 | 内容 |
|---|---|
| `src/common` | 协议常量、地址、路径、启动 server |
| `src/server` | 后台主控程序。`server` 只负责组装；`hub` 分派请求和事件，`connection` 消息收发；`terminals` 全部终端，`session` 一个终端，`pty` 进程，`terminal` 终端内容，`status` agent 状态；`files` 用工作线程读取 git 分支；`machines` 转发到其它机器 |
| `src/cli` | `cerdr` 命令 |
| `src/window/api` | QML 模块 `Cerdr`，mod 能使用的全部内容：`cerdr_api` 入口，`terminals` 终端及状态，`theme` 颜色和字体，`terminal_view` 绘制和输入；`server_link` 连接，不提供给 mod |
| `src/window/shell` | QML 模块 `Cerdr.Shell`，窗口框架：`Main` 布局、焦点、快捷键和提示；`Workspace`、`AgentList`、`NewAgent` 在 3.2 改为 mod |

## 必须遵守

- 模块的划分和依赖方向见 `docs/architecture.md` 第 1 节。增加请求或事件时，在所属模块中向 `hub` 登记，不修改 `hub`。
- server 的主循环不读取用户的目录和文件，它们可能没有响应；使用工作线程，见 `files.cpp`。
- 界面使用 `Cerdr.theme` 的颜色和字体，不写死。`AgentList`、`NewAgent`、`Workspace` 只引用 `Cerdr`。
- `cerdr-server` 和 `cerdr` 不依赖 Qt。
- 终端地址总是带机器名（`TermAddr`）。
- 窗口只通过协议做事，不直接读写项目文件或启动命令；启动本机 server 和读取自己的设置除外。
- 协议有变化时，同时更新 `docs/protocol.md` 和 `tests/protocol_test.py`。测试要在 `local` 和 `remote` 两种方式下都通过。
- 其它机器只能发来应答和 `fromMachine` 中列出的事件，不能让本机执行任何操作。

## 已知的坑

- `QFontDatabase::systemFont(FixedFont)` 在这台机器上返回的字体并不等宽，应使用 `monospace`。
- 绘制文字时重复使用 `QFont` 对象，颜色用 `QSGTextNode::setColor`。每次新建字体或使用排版格式会慢 3 倍以上。
- 测试输入要等上一条命令结束，否则提前输入的字符会混入画面。
- 测量速度时确认确实重新绘制过（`paintCount`），并且没有其它测试同时运行，否则会慢一倍以上。
- 场景图中的容器节点要用 `QSGTransformNode`；普通 `QSGNode` 显示之后再加入的内容会丢失位置，画到窗口左上角。截图时留意左上角有没有多余的内容。
- QML 的 Repeater 里不要写 `win: win` 这类同名属性，右边取到的是组件自己尚未赋值的属性。

`herdr/`、`herdr-core/`、`herdr-app/` 是参考源码，不属于本项目，不要修改。
