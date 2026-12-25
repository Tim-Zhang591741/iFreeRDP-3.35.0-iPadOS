#!/bin/bash
# 隔离桌面里复现“录制中的屏幕被停用”：run.sh 名称 占位 颜色缓存大小 轮数   DAEMON=服务端程序
# 桌面有两块虚拟屏：Meta-0 当作电脑屏幕，Meta-1 当作 iPad 屏。每轮：镜像、连接、停用 Meta-0、移动指针、断开。
set -u; here=$(cd "$(dirname "$0")" && pwd); out=$here/out/$1; rm -rf "$out"; mkdir -p "$out" "$here/home/$1"
export DAEMON=${DAEMON:-$here/../../../build/src/gnome-remote-desktop-daemon} CURSOR=$2 CACHE=$3 ROUNDS=$4 OUT=$out HERE=$here DELAY=${DELAY:-0.3}
timeout ${LIMIT:-280} bwrap --unshare-net --unshare-pid --cap-add CAP_NET_ADMIN --die-with-parent --dev-bind / / --proc /proc --tmpfs /run/user/$(id -u) --tmpfs /tmp \
  --setenv XDG_RUNTIME_DIR /run/user/$(id -u) --setenv HOME "$here/home/$1" --unsetenv WAYLAND_DISPLAY --unsetenv DISPLAY --unsetenv DBUS_SESSION_BUS_ADDRESS --setenv LIBGL_ALWAYS_SOFTWARE 1 \
  --setenv XDG_CONFIG_HOME "$here/home/$1/.config" --setenv XDG_CACHE_HOME "$here/home/$1/.cache" --setenv XDG_DATA_HOME "$here/home/$1/.local/share" --setenv XDG_CURRENT_DESKTOP GNOME --chdir "$here/.." \
  dbus-run-session -- bash "$here/inner.sh" 2>"$out/sh.log"
