#!/bin/bash
# 第一个连接突然失联（丢掉它的包），几秒后第二个连接接上：gone.sh 名字 服务端 间隔秒 占满缓冲(0/1)
set -u; here=$(cd "$(dirname "$0")" && pwd); cd "$here"; out=$here/out/$1; rm -rf "$out"; mkdir -p "$out"; export NAME=$1 MONITOR=1280x960@60 OUT=$out DAEMON=$2 GAP=$3
timeout 58 unshare -U --map-current-user --keep-caps -n bash -c '
  ip link set lo up; tc qdisc add dev lo root netem delay 16ms
  ( until [ -s $OUT/cut ]; do sleep .05; done; P=$(cat $OUT/cut)
    nft -f - <<<"table ip t { chain o { type filter hook output priority 0; tcp sport $P drop; tcp dport $P drop; }; }" 2>>$OUT/log; echo "丢掉端口 $P 的包：$?" >>$OUT/log ) &
  exec setpriv --ambient-caps=-all --inh-caps=-all bash desk.sh bash -c "$0"' '
  openssl req -x509 -newkey rsa:2048 -nodes -keyout /tmp/k -out /tmp/c -subj /CN=t -days 2 2>/dev/null
  S=org.gnome.desktop.remote-desktop.rdp; gsettings set $S tls-cert /tmp/c; gsettings set $S tls-key /tmp/k; gsettings set $S screen-share-mode extend; gsettings set $S port 3390; gsettings set $S negotiate-port false; gsettings set $S enable true; gsettings set $S view-only false
  python3 ticker.py >/dev/null 2>&1 & sleep 2
  export GNOME_REMOTE_DESKTOP_TEST_RDP_USERNAME=TestU GNOME_REMOTE_DESKTOP_TEST_RDP_PASSWORD=TestPw KA=1
  $DAEMON >$OUT/daemon.log 2>&1 & sleep 9
  mons(){ gdbus call --session -d org.gnome.Mutter.DisplayConfig -o /org/gnome/Mutter/DisplayConfig -m org.gnome.Mutter.DisplayConfig.GetCurrentState | grep -o "Meta-[0-9]*" | sort -u | tr "\n" " "; }
  now(){ date +%T.%3N; }
  mkfifo /tmp/f1; ./client 3390 17 1280 960 $OUT </tmp/f1 >$OUT/one 2>/dev/null & exec 7>/tmp/f1; echo "w 40000" >&7; sleep 4
  echo "第一个连上后的屏幕 $(mons)" >>$OUT/log; ss -Htnp state established dport = :3390 | grep -o "127.0.0.1:[0-9]* *127.0.0.1:3390" | head -1 | sed "s/127.0.0.1:\([0-9]*\) .*/\1/" >/tmp/p; cp /tmp/p $OUT/cut
  sleep $GAP; echo "第二个开始 $(now) 屏幕 $(mons)" >>$OUT/log
  printf "w 3000\ns two\n!touch /tmp/up\nw 2000\n" | ./client 3390 17 1280 960 $OUT >$OUT/two 2>/dev/null &
  for i in $(seq 100); do [ -e /tmp/up ] && break; sleep .1; done; echo "第二个连上后的屏幕 $(mons)，连接数 $(ss -Htn state established sport = :3390 | wc -l)" >>$OUT/log; wait $!; echo "第二个退出 $?" >>$OUT/log' >/dev/null 2>$out/err
echo "== $1"; cat "$out/log"; grep -v '停顿\|INFO' "$out/two" | cut -c1-60 | sed 's/^/  二：/' ; true
