#!/bin/bash
# 在隔离的无界面 GNOME 桌面里运行命令：desk.sh 命令...   只在沙箱里做检验用，碰不到真实桌面
here=$(cd "$(dirname "$0")" && pwd); home=$here/home/${NAME:-x}; mkdir -p "$home"
exec bwrap --unshare-pid --cap-add CAP_NET_ADMIN --die-with-parent --dev-bind / / --proc /proc --tmpfs /run/user/$(id -u) --tmpfs /tmp --setenv XDG_RUNTIME_DIR /run/user/$(id -u) --setenv HOME "$home" \
  --unsetenv WAYLAND_DISPLAY --unsetenv DISPLAY --unsetenv DBUS_SESSION_BUS_ADDRESS --setenv LIBGL_ALWAYS_SOFTWARE 1 --setenv GSK_RENDERER "${GSK:-cairo}" \
  --setenv XDG_CONFIG_HOME "$home/.config" --setenv XDG_DATA_HOME "$home/.local/share" --setenv XDG_CACHE_HOME "$home/.cache" --setenv MOZ_ENABLE_WAYLAND 1 --setenv XDG_CURRENT_DESKTOP GNOME --setenv LANG zh_CN.UTF-8 \
  --chdir "$here" dbus-run-session -- bash -c '
  pipewire >/dev/null 2>&1 & sleep .5; wireplumber >/dev/null 2>&1 & sleep .5
  gsettings set org.gnome.desktop.interface enable-animations true
  mutter --headless ${X11---no-x11} ${MONITOR:+--virtual-monitor $MONITOR} --wayland-display=wayland-t >home/${NAME:-x}.log 2>&1 &
  for i in $(seq 40); do [ -S $XDG_RUNTIME_DIR/wayland-t ] && break; sleep .5; done; sleep 3
  export WAYLAND_DISPLAY=wayland-t; "$@"; r=$?; kill $(jobs -p) 2>/dev/null; exit $r' _ "$@"
