#!/bin/sh
# 在应用菜单中加入 cerdr，只写入 ~/.local/share，不需要管理员权限。install.sh --remove 去掉
# Adds cerdr to the application menu. Writes only to ~/.local/share. install.sh --remove takes it out
set -eu
here=$(cd "$(dirname "$0")" && pwd -P)
data=${XDG_DATA_HOME:-$HOME/.local/share}
entry=$data/applications/cerdr.desktop
icon=$data/icons/hicolor/scalable/apps/cerdr.svg
case ${LC_ALL:-${LC_MESSAGES:-${LANG:-}}} in zh*) chinese=1 ;; *) chinese= ;; esac
say() { if [ "$chinese" ]; then echo "$1"; else echo "$2"; fi; }

if [ "${1:-}" = --remove ]; then
  rm -f "$entry" "$icon"
  say "已经从应用菜单中去掉。" "Removed from the application menu."
else
  mkdir -p "$(dirname "$entry")" "$(dirname "$icon")"
  cp "$here/cerdr.svg" "$icon"
  while IFS= read -r line; do
    case $line in Exec=*) printf 'Exec="%s/bin/cerdr"\n' "$here" ;; *) printf '%s\n' "$line" ;; esac
  done < "$here/cerdr.desktop" > "$entry"
  say "应用菜单中已经有 cerdr。移动了这个文件夹以后，请再运行一次。" "cerdr is now in the application menu. Run this again after moving this folder."
fi
# 有的桌面要更新以后才显示
if command -v update-desktop-database > /dev/null; then update-desktop-database -q "$data/applications" || true; fi
