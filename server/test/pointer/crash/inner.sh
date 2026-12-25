ip link set lo up; pipewire >/dev/null 2>&1 & sleep .5; wireplumber >/dev/null 2>&1 & sleep .5
gdb -q -batch -ex "handle SIGPIPE SIGUSR1 nostop noprint" -ex run -ex "bt 14" --args mutter --headless --no-x11 --virtual-monitor 2560x1920@60 --virtual-monitor 2560x1920@60 --wayland-display=wayland-t >$OUT/mutter.log 2>&1 &
for i in $(seq 60); do [ -S $XDG_RUNTIME_DIR/wayland-t ] && break; sleep .5; done; sleep 3
export WAYLAND_DISPLAY=wayland-t
openssl req -x509 -newkey rsa:2048 -nodes -keyout /tmp/k -out /tmp/c -subj /CN=t -days 2 2>/dev/null
S=org.gnome.desktop.remote-desktop.rdp; gsettings set $S tls-cert /tmp/c; gsettings set $S tls-key /tmp/k; gsettings set $S screen-share-mode mirror-primary; gsettings set $S port 3390; gsettings set $S negotiate-port false; gsettings set $S enable true; gsettings set $S view-only false
gdctl show >$OUT/gdctl.txt 2>&1; mode=$(grep -o '2560x1920@[0-9.]*' $OUT/gdctl.txt | head -1)
OUTAPP=/tmp/app.log python3 app.py >/dev/null 2>&1 &
mirror() { gdctl set -L --primary --scale ${S1:-1} -M Meta-0 --mode $mode -M Meta-1 --mode $mode; }
ipad() { gdctl set -L --primary --scale ${S2:-1} -M Meta-1 --mode $mode; }
export GNOME_REMOTE_DESKTOP_TEST_RDP_USERNAME=TestU GNOME_REMOTE_DESKTOP_TEST_RDP_PASSWORD=TestPw
mirror; $DAEMON >$OUT/daemon.log 2>&1 & sleep 3
{ for i in $(seq ${MOVES:-150}); do echo "m $((i*97%2560)) $((100+i*2))"; done; echo "s end"; } >/tmp/cmd
for r in $(seq $ROUNDS); do
  mirror || break; sleep .3
  timeout 20 ./rdp 3390 $CACHE 2560 1920 $OUT </tmp/cmd >$OUT/log 2>$OUT/rdp.err & c=$!
  for i in $(seq 60); do [ $(grep -c "cursor is drawn by" $OUT/daemon.log) -ge $r ] && break; sleep .05; done
  sleep $DELAY; ipad || { echo "第 $r 轮：桌面没有回应"; break; }
  wait $c; echo "第 $r 轮 rdp=$?"
done
sleep 1; grep -A14 -m1 "SIGSEGV" $OUT/mutter.log || echo "桌面没有崩溃"
