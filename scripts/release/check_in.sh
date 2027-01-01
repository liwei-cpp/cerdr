#!/bin/sh
# 在一个发行版的容器里检查发布的文件，X11 和 Wayland 各一遍。用法：check_in.sh <镜像> <cerdr-….tar.gz> <画面放在哪个目录>
# 容器里只装一般的桌面都有的库，以及虚拟的显示器
set -eu
here=$(cd "$(dirname "$0")" && pwd)
source=$(cd "$here/../.." && pwd)
image=$1 package=$(realpath "$2")
mkdir -p "$3"
shots=$(realpath "$3")
engine=$(command -v docker || command -v podman)

"$engine" run --rm --shm-size=1g -v "$source:/source:ro" -v "$package:/$(basename "$package"):ro" -v "$shots:/shots" "$image" sh -euc '
  if command -v apt-get > /dev/null; then
    export DEBIAN_FRONTEND=noninteractive
    apt-get -qq update
    apt-get -qq install -y --no-install-recommends python3 git xvfb weston fonts-dejavu-core fonts-noto-cjk libgl1 libglx-mesa0 libegl1 libopengl0 libgbm1 \
      libegl-mesa0 libgl1-mesa-dri libnss3 libfontconfig1 libdbus-1-3 libasound2t64 libx11-xcb1 libglib2.0-0t64 libwayland-egl1 libgssapi-krb5-2 > /dev/null
  elif command -v dnf > /dev/null; then
    # 默认每秒只有 1 KB 也不换镜像，有一次十几分钟都没有装完
    dnf -qy --setopt=minrate=500k --setopt=timeout=15 --setopt=retries=10 install python3 git-core xorg-x11-server-Xvfb weston dejavu-sans-mono-fonts google-noto-sans-cjk-vf-fonts mesa-libGL mesa-libEGL mesa-dri-drivers mesa-libgbm \
      libglvnd-opengl nss fontconfig dbus-libs alsa-lib libX11-xcb glib2 libwayland-egl krb5-libs > /dev/null
  else
    pacman -Syuq --noconfirm --noprogressbar python git xorg-server-xvfb weston ttf-dejavu noto-fonts-cjk mesa libglvnd nss fontconfig alsa-lib glib2 krb5 > /dev/null
  fi
  package=$(ls /cerdr-*.tar.gz)
  name=$(. /etc/os-release && echo "$ID-${VERSION_ID:-rolling}")
  result=0
  Xvfb :7 -screen 0 1280x800x24 > /dev/null 2>&1 &
  sleep 2
  echo "== $name，X11"
  DISPLAY=:7 QT_QPA_PLATFORM=xcb python3 -I /source/scripts/release/check.py "$package" "/shots/$name-x11.png" || result=1
  mkdir -pm 700 /tmp/weston
  XDG_RUNTIME_DIR=/tmp/weston weston --backend=headless --width=1280 --height=800 --socket=check > /tmp/weston/log 2>&1 &
  sleep 2
  echo "== $name，Wayland"
  WAYLAND_DISPLAY=/tmp/weston/check QT_QPA_PLATFORM=wayland python3 -I /source/scripts/release/check.py "$package" "/shots/$name-wayland.png" || { result=1; tail -5 /tmp/weston/log; }
  exit $result'
