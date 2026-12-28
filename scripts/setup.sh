#!/bin/sh
# 准备编译 cerdr 所需的 libghostty-vt，以及自带的编辑器使用的 Monaco。只写入本项目目录，不影响系统。
# 已经完成的步骤会自动跳过；更换版本时只需修改下面的常量。
set -eu
cd "$(dirname "$0")/.."

ZIG_VERSION=0.16.0
ZIG_SHA256=70e49664a74374b48b51e6f3fdfbf437f6395d42509050588bd49abe52ba3d00
# 与 herdr-core 使用的版本相同，支持 OSC 7501
GHOSTTY_COMMIT=1e5cdb865807abc990181efb8ebfa9122955cce2
# VS Code 使用的编辑器组件，见 docs/mod-design.md 第 4 节“代码编辑器与语言支持”
MONACO_VERSION=0.58.0
MONACO_SHA256=253af1cef64c21ada6743ab7b6786116fa00e30a0a42107f860e7a745d0ebfde

if [ "$(uname -sm)" != "Linux x86_64" ]; then
  echo "目前只支持 Linux x86_64" >&2
  exit 1
fi

root=$PWD
zig_name=zig-x86_64-linux-$ZIG_VERSION
mkdir -p .toolchain third_party

if [ ! -x ".toolchain/$zig_name/zig" ]; then
  echo "下载 Zig $ZIG_VERSION"
  curl -fL -o ".toolchain/$zig_name.tar.xz" "https://ziglang.org/download/$ZIG_VERSION/$zig_name.tar.xz"
  echo "$ZIG_SHA256  .toolchain/$zig_name.tar.xz" | sha256sum -c -
  tar -xf ".toolchain/$zig_name.tar.xz" -C .toolchain
fi

if [ "$(git -C third_party/ghostty rev-parse HEAD 2>/dev/null || true)" != "$GHOSTTY_COMMIT" ]; then
  echo "下载 libghostty 源码"
  mkdir -p third_party/ghostty
  # 用 --git-dir 判断，避免误用外层的 cerdr 仓库
  [ -d third_party/ghostty/.git ] || git -C third_party/ghostty init -q
  git -C third_party/ghostty fetch -q --depth 1 https://github.com/ghostty-org/ghostty.git "$GHOSTTY_COMMIT"
  git -C third_party/ghostty -c advice.detachedHead=false checkout -q FETCH_HEAD
fi

built=.toolchain/ghostty-vt/commit
if [ "$(cat $built 2>/dev/null || true)" != "$GHOSTTY_COMMIT" ]; then
  echo "编译 libghostty-vt，大约需要几分钟"
  rm -rf .toolchain/ghostty-vt
  (cd third_party/ghostty &&
    ZIG_GLOBAL_CACHE_DIR="$root/.toolchain/zig-cache" "$root/.toolchain/$zig_name/zig" build \
      -Demit-lib-vt -Doptimize=ReleaseFast --prefix "$root/.toolchain/ghostty-vt")
  echo "$GHOSTTY_COMMIT" > $built
fi
monaco=third_party/monaco
if [ "$(cat $monaco/version 2>/dev/null || true)" != "$MONACO_VERSION" ]; then
  echo "下载 Monaco $MONACO_VERSION"
  rm -rf $monaco
  mkdir -p $monaco
  curl -fL -o $monaco/package.tgz "https://registry.npmjs.org/monaco-editor/-/monaco-editor-$MONACO_VERSION.tgz"
  echo "$MONACO_SHA256  $monaco/package.tgz" | sha256sum -c -
  # 只要编译好的部分和许可
  tar -xzf $monaco/package.tgz -C $monaco --strip-components=1 package/LICENSE package/ThirdPartyNotices.txt package/min/vs
  mv $monaco/min/vs $monaco/vs
  rmdir $monaco/min
  rm $monaco/package.tgz
  echo "$MONACO_VERSION" > $monaco/version
fi
echo "准备完成。第一次下载 Monaco 以后，要重新运行一次 cmake -S . -B build，编辑器才会加入"
