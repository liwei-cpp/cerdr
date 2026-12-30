#!/bin/sh
# 准备编译 cerdr 所需的 libghostty-vt，以及自带的编辑器使用的 Monaco 和预览 Markdown 的几个库。只写入本项目目录，不影响系统。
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
# 预览 Markdown：解析，去掉不安全的内容，代码着色，流程图。见 docs/mod-design.md 第 4 节“文件预览”
MARKDOWN_IT_VERSION=15.3.0
MARKDOWN_IT_SHA256=f3991d2a0d1032410565d3340fbce5ea4529490f230a94dc5554ec9e6faa2710
DOMPURIFY_VERSION=3.5.2
DOMPURIFY_SHA256=a246b080ef20370b5700c0c6aa49290c31b16ac71fe4a5d4eac84db691d363a0
HIGHLIGHT_VERSION=11.13.0
HIGHLIGHT_SHA256=8e4c711599f5dc4fb4000ab3c3d4fe5ae6d5057405c7e8f99eea7850fa8c3f8c
MERMAID_VERSION=13.0.0
MERMAID_SHA256=b53f1c4cf2da9c6c17fc1f09c47e5468a53df95b946bf971de53fcd675e0400f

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
# 预览 Markdown 的库。每个只要编译好的一个文件和许可
web=third_party/web
fetch() {  # 名称 地址 校验值 压缩包中的文件
  curl -fL -o $web/package.tgz "https://registry.npmjs.org/$2"
  echo "$3  $web/package.tgz" | sha256sum -c -
  tar -xzf $web/package.tgz -C $web --transform "s|.*/LICENSE$|$1.LICENSE.txt|;s|.*/||" package/LICENSE "package/$4"
  rm $web/package.tgz
}
web_version="$MARKDOWN_IT_VERSION $DOMPURIFY_VERSION $HIGHLIGHT_VERSION $MERMAID_VERSION"
if [ "$(cat $web/version 2>/dev/null || true)" != "$web_version" ]; then
  echo "下载预览 Markdown 的库"
  rm -rf $web
  mkdir -p $web
  fetch markdown-it "markdown-it/-/markdown-it-$MARKDOWN_IT_VERSION.tgz" $MARKDOWN_IT_SHA256 dist/browser/markdown-it.umd.min.js
  fetch dompurify "dompurify/-/dompurify-$DOMPURIFY_VERSION.tgz" $DOMPURIFY_SHA256 dist/purify.min.js
  fetch highlight "@highlightjs/cdn-assets/-/cdn-assets-$HIGHLIGHT_VERSION.tgz" $HIGHLIGHT_SHA256 highlight.min.js
  fetch mermaid "mermaid/-/mermaid-$MERMAID_VERSION.tgz" $MERMAID_SHA256 dist/mermaid.min.js
  mv $web/markdown-it.umd.min.js $web/markdown-it.min.js
  echo "$web_version" > $web/version
fi
echo "准备完成。第一次下载 Monaco 和预览 Markdown 的库以后，要重新运行一次 cmake -S . -B build，它们才会加入"
