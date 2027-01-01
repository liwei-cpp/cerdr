# cerdr

[中文](README.zh.md)

A desktop program for running several coding agents side by side, such as Claude Code. Each one has a real terminal in its own workspace, and you can see at a glance which ones are working, done, or waiting for you.

It is an experiment for personal use, inspired by [herdr](https://github.com/herdrdev/herdr). It is developed mostly with Claude. Expect rough edges.

## What it does

- **Agents keep running** when you close the window. After a restart, workspaces and Claude Code conversations come back.
- **Workspaces** are grouped by git project and can each have their own git worktree.
- **Review and approve** changes in a panel: comment on lines, and the comments go back to the agent.
- **Everything you see is a mod** written in QML and JavaScript, optionally with C++. Mods can be replaced or added. An editor with C++ and QML support, Markdown preview, notes and a PDF reader are in [cerdr-mods](https://github.com/liwei-cpp/cerdr-mods); install them from the settings.
- **Layouts** decide where panels go and how they look, down to pictures, colors and sounds. An example with pictures is in [cerdr-layouts](https://github.com/liwei-cpp/cerdr-layouts), also installed from the settings.

## Download

Linux on x86_64 only for now. Get it from the [releases page](https://github.com/liwei-cpp/cerdr/releases), unpack it and run it. You do not need to install Qt:

```sh
tar -xzf cerdr-0.1.1-linux-x86_64.tar.gz
cerdr-0.1.1-linux-x86_64/bin/cerdr
```

Run the `install.sh` in it to add cerdr to the application menu. To move to a newer version, just unpack that one: your settings and the mods you installed are in `~/.config/cerdr` and stay as they are. The interface is in English or Chinese, following the system.

Every release is opened and checked automatically on Ubuntu 24.04 and 26.04, Debian 13, Fedora 45 and Arch Linux, with both X11 and Wayland. It needs glibc 2.38, so older systems will not work.

## Build from source

cerdr is developed on Fedora 45 with GCC 16 and Qt 6.12; the releases are built with GCC 14 and Qt 6.11.

```sh
sudo dnf install git curl cmake ninja-build gcc-c++ libuv-devel \
  qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtsvg qt6-qtimageformats qt6-qtwebengine qt6-qtpdf
```

```sh
scripts/setup.sh        # once: downloads Zig, libghostty-vt and a few libraries into this folder
cmake -S . -B build -G Ninja
cmake --build build
build/bin/cerdr
```

## Writing mods and layouts

See [Writing mods](docs/en/writing-mods.md) and the [examples](examples). The other documents in [docs](docs) are design notes in Chinese.

## License

[MIT](LICENSE). `third_party/nlohmann` has its own [license](third_party/nlohmann/LICENSE.MIT). The libraries that `scripts/setup.sh` downloads are not part of this repository and have their own licenses.
