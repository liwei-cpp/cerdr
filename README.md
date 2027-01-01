# cerdr

[中文](README.zh.md)

A desktop program for running several coding agents side by side, such as Claude Code. Each one has a real terminal in its own workspace, and you can see at a glance which ones are working, done, or waiting for you.

It is an experiment for personal use, inspired by [herdr](https://github.com/herdrdev/herdr). It is developed mostly with Claude. Expect rough edges.

## What it does

- **Agents keep running** when you close the window. After a restart, workspaces and Claude Code conversations come back.
- **Workspaces** are grouped by git project and can each have their own git worktree.
- **Review and approve** changes in a panel: comment on lines, and the comments go back to the agent.
- **Everything you see is a mod** written in QML and JavaScript, optionally with C++. Mods can be replaced or added. An editor with C++ and QML support, Markdown preview, notes and a PDF reader are in [cerdr-mods](https://github.com/liwei-cpp/cerdr-mods); install them from the settings.
- **Layouts** decide where panels go and how they look, down to pictures, colors and sounds.

## Requirements

Linux on x86_64 only for now, developed on Fedora 45 with GCC 16 and Qt 6.12. Other versions have not been tried.

```sh
sudo dnf install git curl cmake ninja-build gcc-c++ libuv-devel \
  qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtsvg qt6-qtwebengine qt6-qtpdf
```

## Build and run

```sh
scripts/setup.sh        # once: downloads Zig, libghostty-vt and a few libraries into this folder
cmake -S . -B build -G Ninja
cmake --build build
build/bin/cerdr
```

The interface is in English or Chinese, following the system.

## Writing mods and layouts

See [Writing mods](docs/en/writing-mods.md) and the [examples](examples). The other documents in [docs](docs) are design notes in Chinese.

## License

[MIT](LICENSE). `third_party/nlohmann` has its own [license](third_party/nlohmann/LICENSE.MIT). The libraries that `scripts/setup.sh` downloads are not part of this repository and have their own licenses.
