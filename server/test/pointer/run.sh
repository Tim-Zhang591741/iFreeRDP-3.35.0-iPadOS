#!/bin/bash
# 在断网的隔离桌面里起真实服务端并连接：run.sh 输出目录 颜色缓存大小 占位 模式(extend|mirror-primary) < 命令
set -u; here=$(cd "$(dirname "$0")" && pwd); cd "$here"; out=$here/out/$1; mkdir -p "$out"; cat >"$out/cmd"; rm -f "$out/app.log"
NAME=$1 MONITOR=${MONITOR:-1280x960@60} DAEMON=${DAEMON:-$here/../../build/src/gnome-remote-desktop-daemon}
export OUTAPP=$out/app.log NAME MONITOR; mkdir -p home
timeout 100 bwrap --unshare-net --dev-bind / / --proc /proc bash "$here/desk.sh" bash -c '
  ip link set lo up 2>/dev/null; out=$1; exec 2>>$out/sh.log
  openssl req -x509 -newkey rsa:2048 -nodes -keyout /tmp/k -out /tmp/c -subj /CN=t -days 2 2>/dev/null
  S=org.gnome.desktop.remote-desktop.rdp; gsettings set $S tls-cert /tmp/c; gsettings set $S tls-key /tmp/k; gsettings set $S screen-share-mode $4; gsettings set $S port 3390; gsettings set $S negotiate-port false; gsettings set $S enable true; gsettings set $S view-only false
  gsettings set org.gnome.desktop.interface cursor-size ${SIZE:-24}
  python3 app.py >>$out/app.log & sleep 2
  export GNOME_REMOTE_DESKTOP_TEST_RDP_USERNAME=TestU GNOME_REMOTE_DESKTOP_TEST_RDP_PASSWORD=TestPw
  $5 >$out/daemon.log 2>&1 & d=$!; sleep 3
  timeout 60 ./rdp 3390 $2 ${W:-1280} ${H:-960} $out <$out/cmd >$out/log 2>$out/rdp.err; echo "rdp=$?"; cat $out/log; kill $d
' _ "$out" "$2" "$3" "$4" "$DAEMON" 2>&1 | grep -v "dbus-daemon\|portal\|^$\|fuse\|SpiReg"
