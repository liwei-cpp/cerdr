#!/bin/sh
# server 和命令行要能装到没有图形界面的机器上，不能链接 Qt
for f in "$@"; do
  if ldd "$f" | grep -i 'libqt'; then echo "$f 依赖了 Qt"; exit 1; fi
done
