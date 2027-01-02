#!/bin/bash
# 在单独的虚拟显示器里运行一个测试，由 Mesa 用处理器计算 OpenGL，供没有显卡的电脑使用。
# 每个测试各用一个，否则会互相抢走键盘焦点。用法：virtual_display.sh <命令…>
# 编号由这里决定：Xvfb 用 -displayfd 自己选时从 0 开始，不看锁文件，会抢走用户桌面正在用的显示器，结束时还删掉它
sockets=/tmp/.X11-unix
mkdir -m 1777 $sockets 2> /dev/null
for ((number = 1000 + $$ % 50000, tries = 0; tries < 20; ++number, ++tries)); do
  [ -e "$sockets/X$number" ] && continue
  Xvfb ":$number" -screen 0 1600x1000x24 -nolisten tcp 2> /dev/null &
  display=$!
  trap 'kill $display 2> /dev/null; wait $display 2> /dev/null' EXIT
  # 别的测试同时选了这个编号时，只有锁文件中写着的那个能用，另一个会自己结束
  for ((i = 0; i < 400; ++i)); do
    kill -0 $display 2> /dev/null || continue 2
    [ -S "$sockets/X$number" ] && [ "$(tr -d ' ' < "/tmp/.X$number-lock" 2> /dev/null)" -eq $display ] && break 2
    sleep 0.05
  done
  break
done
if ! [ -S "$sockets/X$number" ] || ! kill -0 "$display" 2> /dev/null; then echo "Xvfb 没有启动"; exit 1; fi
# 不用 offscreen：那样窗口没有真的显示，用处理器计算时经常读不回画面
env -u WAYLAND_DISPLAY DISPLAY=":$number" QT_QPA_PLATFORM=xcb LIBGL_ALWAYS_SOFTWARE=1 "$@"
