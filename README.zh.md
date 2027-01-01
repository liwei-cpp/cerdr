# cerdr

[English](README.md)

用来同时管理多个编程 agent（例如 Claude Code）的桌面程序。每个 agent 在自己的工作区里有一个真正的终端，哪个在工作、哪个做完了、哪个在等你，一眼就能看到。

这是自用的试验项目，受到 [herdr](https://github.com/herdrdev/herdr) 的启发，主要用 Claude 开发，还有不完善的地方。

## 能做什么

- **关掉窗口以后 agent 继续运行。**重启以后，工作区和 Claude Code 的对话都会恢复。
- **工作区**按 git 项目分组，可以各用一个 git worktree。
- **审阅和确认修改**：在面板里对具体的行写意见，意见交回给 agent。
- **窗口里看得见的都是 mod**，用 QML 和 JavaScript 写，也可以加上 C++，能够替换和增加。编辑器（支持 C++ 和 QML）、Markdown 预览、笔记和 PDF 阅读器在 [cerdr-mods](https://github.com/liwei-cpp/cerdr-mods)，从设置里安装。
- **layout** 决定面板怎样摆放、什么样子，包括图片、颜色和声音。

## 需要什么

目前只支持 x86_64 的 Linux，在 Fedora 45、GCC 16 和 Qt 6.12 上开发，没有试过别的版本。

```sh
sudo dnf install git curl cmake ninja-build gcc-c++ libuv-devel \
  qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtsvg qt6-qtwebengine qt6-qtpdf
```

## 编译和运行

```sh
scripts/setup.sh        # 首次运行：把 Zig、libghostty-vt 和几个库下载到本目录
cmake -S . -B build -G Ninja
cmake --build build
build/bin/cerdr
```

界面有中文和英文，跟随系统的语言。

## 编写 mod 和 layout

见[编写 mod 和 layout](docs/writing-mods.md) 和[示例](examples)。设计文档在 [docs](docs) 中，从[路线图](docs/roadmap.md)开始看。

## 许可证

[MIT](LICENSE)。`third_party/nlohmann` 有自己的[许可证](third_party/nlohmann/LICENSE.MIT)。`scripts/setup.sh` 下载的库不在这个仓库里，各有自己的许可证。
