# cerdr

[English](README.md)

用来同时管理多个编程 agent（例如 Claude Code）的桌面程序。每个 agent 在自己的工作区里有一个真正的终端，哪个在工作、哪个做完了、哪个在等你，一眼就能看到。

这是自用的试验项目，受到 [herdr](https://github.com/herdrdev/herdr) 的启发，主要用 Claude 开发，还有不完善的地方。

## 能做什么

- **关掉窗口以后 agent 继续运行。**重启以后，工作区和 Claude Code 的对话都会恢复。
- **工作区**按 git 项目分组，可以各用一个 git worktree。
- **审阅和确认修改**：在面板里对具体的行写意见，意见交回给 agent。
- **窗口里看得见的都是 mod**，用 QML 和 JavaScript 写，也可以加上 C++，能够替换和增加。编辑器（支持 C++ 和 QML）、Markdown 预览、笔记和 PDF 阅读器在 [cerdr-mods](https://github.com/liwei-cpp/cerdr-mods)，从设置里安装。
- **layout** 决定面板怎样摆放、什么样子，包括图片、颜色和声音。带图片的例子在 [cerdr-layouts](https://github.com/liwei-cpp/cerdr-layouts)，同样从设置里安装。

## 下载

目前只支持 x86_64 的 Linux。从[发布页面](https://github.com/liwei-cpp/cerdr/releases)下载，解开就能运行，不需要安装 Qt：

```sh
tar -xzf cerdr-0.1.1-linux-x86_64.tar.gz
cerdr-0.1.1-linux-x86_64/bin/cerdr
```

运行其中的 `install.sh`，应用菜单里就有 cerdr。换新版本时，解开新的就可以：设置和另外安装的 mod 在 `~/.config/cerdr`，不受影响。界面有中文和英文，跟随系统的语言。

每次发布都自动在 Ubuntu 24.04 和 26.04、Debian 13、Fedora 45 和 Arch Linux 里打开检查，X11 和 Wayland 都有。需要 glibc 2.38，更旧的系统不能用。

## 从源码编译

在 Fedora 45 上用 GCC 16 和 Qt 6.12 开发；发布的文件用 GCC 14 和 Qt 6.11 编译。

```sh
sudo dnf install git curl cmake ninja-build gcc-c++ libuv-devel \
  qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtsvg qt6-qtimageformats qt6-qtwebengine qt6-qtpdf
```

```sh
scripts/setup.sh        # 首次运行：把 Zig、libghostty-vt 和几个库下载到本目录
cmake -S . -B build -G Ninja
cmake --build build
build/bin/cerdr
```

## 编写 mod 和 layout

见[编写 mod 和 layout](docs/writing-mods.md) 和[示例](examples)。设计文档在 [docs](docs) 中，从[路线图](docs/roadmap.md)开始看。

## 许可证

[MIT](LICENSE)。`third_party/nlohmann` 有自己的[许可证](third_party/nlohmann/LICENSE.MIT)。`scripts/setup.sh` 下载的库不在这个仓库里，各有自己的许可证。
