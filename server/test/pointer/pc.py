# 模拟有人在电脑上移动实体鼠标：pc.py dx dy [步数 间隔毫秒]
import sys, time
from gi.repository import Gio, GLib
dx, dy = float(sys.argv[1]), float(sys.argv[2]); n = int(sys.argv[3]) if len(sys.argv) > 3 else 1; ms = float(sys.argv[4]) if len(sys.argv) > 4 else 8
bus = Gio.bus_get_sync(Gio.BusType.SESSION); N = 'org.gnome.Mutter.RemoteDesktop'
call = lambda path, iface, m, a=None: bus.call_sync(N, path, iface, m, a, None, 0, -1, None)
s = call('/org/gnome/Mutter/RemoteDesktop', N, 'CreateSession').unpack()[0]; call(s, N + '.Session', 'Start')
for _ in range(n): call(s, N + '.Session', 'NotifyPointerMotionRelative', GLib.Variant('(dd)', (dx, dy))); time.sleep(ms / 1e3)
time.sleep(.05); call(s, N + '.Session', 'Stop')
