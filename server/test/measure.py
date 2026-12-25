#!/usr/bin/env python3
"""在主机上测量服务端：同一条 RDP 连接上重复固定的操作，只记录 TCP 计数与帧统计，不记录对端地址。
用法: measure.py 输出目录 [--rounds N]
      measure.py --compare 旧版的输出目录 新版的输出目录
窗口依次显示五个新页面，再按同样的顺序切回两遍，最后打字、滚动和拖动，每轮约 25 秒。
运行时 iPad 保持连接，iFreeRDP 在前台，桌面不锁定，测量窗口不被遮挡。"""
import argparse, json, os, re, statistics as st, subprocess as sp, sys, threading, time
from pathlib import Path

RT = Path(os.environ.get("XDG_RUNTIME_DIR", "/run/user/%d" % os.getuid()))
TRACE = RT / "grd-v3-trace"
SHARP = 20
SPEED = 900  # 每秒滚动的逻辑像素
UNIT = "gnome-remote-desktop.service"
NEW = tuple("new%d" % i for i in range(5))
BACK = tuple("back%d" % i for i in range(5))


def segments():
    """(名称, 秒)。gap 是停手的时间。"""
    out = [("open", 1.5)] + [(n, 1.8) for n in NEW] + [(n, 1.2) for n in BACK] * 2
    for _ in range(2):
        out += [("type", .8), ("scroll", 1.6), ("gap", .8), ("drag", 1.2), ("gap", .8)]
    return out


def load(first):
    """负载窗口：依次出现新页面，切回看过的页面，然后打字、滚动、拖动。内容先画成贴图，每次屏幕刷新都移动一次。"""
    import cairo, gi
    gi.require_version("Gtk", "4.0")
    from gi.repository import Gdk, GLib, Graphene, Gtk
    segs = segments()
    loop, state = GLib.MainLoop(), {"i": None, "d": 0, "start": None, "scale": 0}
    TILE, LINE, WIDTH, SEED = 880, 22, 1400, 100 * (first + 1)
    # 每段开始时的滚动位置和速度
    base, speed, pos = [], [], 0
    for name, d in segs:
        base.append(pos)
        speed.append(SPEED if name == "scroll" else 0)
        pos += d * speed[-1]
    TILES = int(max(base + [pos]) // TILE) + 3

    def texture(w, h, paint):
        k = state["scale"]
        img = cairo.ImageSurface(cairo.FORMAT_ARGB32, int(w * k), int(h * k))
        c = cairo.Context(img); c.scale(k, k); paint(c); img.flush()
        return Gdk.MemoryTexture.new(img.get_width(), img.get_height(), Gdk.MemoryFormat.B8G8R8A8_PREMULTIPLIED,
                                     GLib.Bytes.new(bytes(img.get_data())), img.get_stride())

    def page(n, dark=False):
        def paint(c):
            c.set_source_rgb(*((.12, .13, .16) if dark else (.98, .98, .98))); c.paint()
            c.set_source_rgb(*((.8, .85, .8) if dark else (.1, .1, .12))); c.set_font_size(15)
            for i in range(TILE // LINE):
                line = (n + SEED) * (TILE // LINE) + i
                c.move_to(12, i * LINE + 16)
                c.show_text("%05d  " % line + " ".join("%x" % ((line * 2654435761 + k * 40503) % 1048573) for k in range(22)))
        return paint

    def box(c):
        c.set_source_rgb(.2, .45, .8); c.paint(); c.set_source_rgb(1, 1, 1); c.set_font_size(15)
        for i in range(15):
            c.move_to(16, 30 + i * 23); c.show_text("window content line %02d  The quick brown fox jumps" % i)

    def typed(n):
        def paint(c):
            c.set_source_rgb(1, 1, 1); c.paint(); c.set_source_rgb(0, 0, 0); c.set_font_size(22)
            c.move_to(10, 28); c.show_text("The quick brown fox jumps over"[:n])
        return paint

    def where(t):
        for i, (_, d) in enumerate(segs):
            if t < d:
                return i, t
            t -= d
        return None, 0

    def step(i, t):
        """画面需要重画的时刻：滚动和拖动每次刷新都画，打字每 0.1 秒，输入光标每 0.4 秒，停手时每 0.2 秒，保证换编码的整屏画面在停手时发出。"""
        name = segs[i][0]
        return i, t if name in ("scroll", "drag") else int(t * 10) if name == "type" else int(t * 2.5) if name in NEW + BACK else int(t * 5) if name == "gap" else 0

    class Load(Gtk.Widget):
        def do_snapshot(self, snap):
            w, h = self.get_width(), self.get_height()
            surface = self.get_native().get_surface()
            if state["scale"] != surface.get_scale():
                state["scale"] = surface.get_scale()
                state["tiles"] = [texture(WIDTH, TILE, page(n)) for n in range(TILES)]
                state["pages"] = [[texture(WIDTH, TILE, page(50 + 2 * k + n, k % 2 == 1)) for n in (0, 1)] for k in range(len(NEW))]
                state["box"] = texture(520, 380, box)
                state["typed"] = [texture(760, 40, typed(n)) for n in range(31)]
                state["start"] = None
            if state["start"] is None:
                state["start"] = time.monotonic()
            i, t = where(time.monotonic() - state["start"])
            if i is None:
                return
            name = segs[i][0]
            if i != state["i"]:
                print("draws", state["d"], flush=True)
                print("mark", time.monotonic(), name, flush=True)
                state["i"], state["d"] = i, 0
            state["d"] += 1
            k = state["scale"]
            # 对齐到屏幕像素，和真实滚动一样，画面只移动、不重新采样。append_scaled_texture 会先按 1 倍大小重采样，2 倍屏上发糊
            align = lambda v: round(v * k) / k
            rect = lambda x, y, rw, rh: Graphene.Rect().init(x, y, rw, rh)
            put = lambda tex, x, y, rw, rh: snap.append_texture(tex, rect(align(x), align(y), rw, rh))
            pages = name in NEW + BACK
            tiles = state["pages"][int(name[-1])] if pages else state["tiles"]
            off = 0 if pages else base[i] + t * speed[i]
            snap.push_clip(rect(0, 0, w, h))
            for n, tex in enumerate(tiles):
                if n * TILE < off + h and (n + 1) * TILE > off:
                    put(tex, 0, n * TILE - off, WIDTH, TILE)
            if name == "type":
                put(state["typed"][min(30, int(t * 10) + 1)], 60, 200, 760, 40)
            if name == "drag" or name == "gap" and segs[i - 1][0] == "drag":
                put(state["box"], (t * 520) % max(1, w - 520) if name == "drag" else 100, 120, 520, 380)
            if int(t * (2.5 if pages else 5)) % 2 and (pages or name == "gap"):  # 闪烁的输入光标
                snap.append_color(Gdk.RGBA(.5, .5, .5, 1), rect(align(60), align(210), 2, 24))
            snap.pop()

    win = Gtk.Window(title="远程桌面测量 · 约 %d 秒后自动关闭" % sum(d for _, d in segs))
    win.set_focusable(False)
    win.set_default_size(1250, 900)
    area = Load()
    win.set_child(area)

    def tick(*_):
        if state["start"] is not None:
            i, t = where(time.monotonic() - state["start"])
            if i is None:
                loop.quit(); return False
            now = step(i, t)
            if now != state.get("step"):
                state["step"] = now
                area.queue_draw()
        return True

    area.add_tick_callback(tick)
    win.connect("close-request", lambda *_: loop.quit())
    win.present()
    loop.run()
    print("draws", state["d"], flush=True)
    print("mark", time.monotonic(), "end", flush=True)


def sock():
    out = sp.run(["ss", "-tinH", "state", "established", "sport = :3389"], capture_output=True, text=True).stdout
    rows = [r for r in re.split(r"\n(?=\S)", out.strip()) if r]
    if len(rows) != 1:
        return None
    r = rows[0]
    g = lambda p, d=0.0: float(m.group(1)) if (m := re.search(p, r)) else d
    rate = re.search(r"delivery_rate (\d+(?:\.\d+)?)([KMG]?)bps", r)
    bw = re.search(r"bbr:\(bw:(\d+(?:\.\d+)?)([KMG]?)bps", r)
    return dict(t=time.monotonic(), cwnd=g(r" cwnd:(\d+)"), bbr=float(bw[1]) * {"": 1, "K": 1e3, "M": 1e6, "G": 1e9}[bw[2]] / 8 if bw else None, q=int(r.split()[1]), unsent=g(r"notsent:(\d+)"), acked=g(r"bytes_acked:(\d+)"),
                rtt=g(r"[^n]rtt:([\d.]+)"), minrtt=g(r"minrtt:([\d.]+)"), retr=g(r"bytes_retrans:(\d+)"),
                rate=float(rate[1]) * {"": 1, "K": 1e3, "M": 1e6, "G": 1e9}[rate[2]] if rate else 0)


def trace(since):
    out = sp.run(["journalctl", "--user", "-u", UNIT, "--since", "@%f" % since, "--no-pager", "-o", "cat"],
                 capture_output=True, text=True).stdout
    enc = [tuple(map(int, m[:13])) + (m[13],) + tuple(map(int, m[14:24])) for m in re.findall(
        r"\[RDP\.Trace\] enc f=(\d+) t=(\d+) wait=(\d+) prep=(\d+) enc=(\d+) send=(\d+) b=(\d+) qp=(\d+) fix=(\d+) area=(\d+) sharpen=(\d+) rate=(\d+) limit=(\d+) "
        r"codec=(h264|hevc|av1-10bit|av1) motion=(-?\d+),(-?\d+) hints=(\d) moved=(\d+)/(\d+) search=(\d+) window=(\d+) used=(-?\d+) stored=(-?\d+) capture=(-?\d+)", out)]
    ack = {}
    for f, t in re.findall(r"\[RDP\.Trace\] ack f=(\d+) t=(\d+)", out):
        ack.setdefault(int(f), int(t))
    return enc, ack


def pct(v, p):
    v = sorted(v)
    return v[min(len(v) - 1, int(len(v) * p))] if v else None


def link_rate(samples):
    """有数据在排队时线路实际送出的速度（MB/s）。只和网络有关。没有排队时为 None。"""
    sent = busy = 0
    for x, y in zip(samples, samples[1:]):
        if min(x["q"], y["q"]) > 30000 and x["unsent"] > 0:
            sent += y["acked"] - x["acked"]; busy += y["t"] - x["t"]
    return sent / busy / 1e6 if busy > .1 else None


def sharp_after(frames, ack, start, end):
    """从 start 起多久 iPad 确认收到清晰画面（毫秒）。到 end 都没有变清晰时，返回这段时间的全长。"""
    coarse = [i for i, e in enumerate(frames) if e[7] > SHARP]
    done = [ack[e[0]] / 1e6 for e in frames[coarse[-1] + 1 if coarse else 0:] if e[0] in ack]
    return ((done[0] if done else end) - start) * 1e3


def analyse(samples, marks, enc, ack):
    """每段一条结果。marks：(时间, 名称, 负载窗口画的帧数)，最后一条是 end。"""
    res = []
    for k, (a, name, draws) in enumerate(marks[:-1]):
        b = marks[k + 1][0]
        s = [x for x in samples if a <= x["t"] < b]
        f = [e for e in enc if a <= e[1] / 1e6 < b]
        if name in ("gap", "open") or len(s) < 5 or not f:
            continue
        r = dict(name=name, link=link_rate(s), rtt=st.median(x["rtt"] for x in s), minrtt=s[-1]["minrtt"])
        if name in NEW + BACK:
            # 换页的那一帧：数据多，或者取用了记住的画面。不算闪烁的输入光标
            page = [i for i, e in enumerate(f) if e[6] > 3000 or e[21] >= 0]
            if not page:
                continue
            shown = lambda e: (ack.get(e[0], b * 1e6) / 1e6 - a) * 1e3
            r.update(first_ms=shown(f[page[0]]), KB=sum(e[6] for e in f) / 1e3, qp_max=max(e[7] for e in f),
                     sharp_ms=sharp_after([e for e in enc if a <= e[1] / 1e6 < b], ack, a, b),
                     used=int(any(e[21] >= 0 for e in f)), place=max(e[21] for e in f), stored=max(e[22] for e in f), search=max(e[19] for e in f) / 1e3)
        elif f := [e for e in f if not e[10]]:
            lat = [(ack[e[0]] - e[1]) / 1e3 for e in f if e[0] in ack]
            r.update(n=len(f), codec=f[-1][13], fps=len(f) / (b - a), load_fps=draws / (b - a), ack=pct(lat, .5), ack_p95=pct(lat, .95),
                     MBps=sum(e[6] for e in f) / 1e6 / (b - a), frame_KB=st.mean(e[6] for e in f) / 1e3,
                     qp=st.mean(e[7] for e in f), prep=pct([e[3] / 1e3 for e in f], .5), enc=pct([e[4] / 1e3 for e in f], .5), search=st.mean(e[19] for e in f) / 1e3)
        res.append({k: round(v, 3) if isinstance(v, float) else v for k, v in r.items()})
    return res


class Invalid(Exception):
    pass


def round_(out, tag, first):
    samples, stop = [], threading.Event()

    def poll():
        while not stop.is_set():
            x = sock()
            if x:
                samples.append(x)
            time.sleep(.04)
    since = time.time()
    th = threading.Thread(target=poll); th.start()
    try:
        p = sp.run([sys.executable, __file__, "--load", str(first)], capture_output=True, text=True, timeout=90)
    finally:
        stop.set(); th.join()
    marks, draws = [], []
    for l in p.stdout.splitlines():
        w = l.split()
        if l.startswith("mark ") and len(w) == 3:
            marks.append([float(w[1]), w[2], 0])
        elif l.startswith("draws "):
            draws.append(int(w[1]))
    if not marks or marks[-1][1] != "end":
        raise Invalid("负载窗口提前关闭：" + p.stderr[-400:])
    if [m[1] for m in marks[:-1]] != [n for n, _ in segments()]:
        raise Invalid("测量窗口没有刷新（桌面锁定、窗口被遮挡或最小化），这轮无效。")
    for m, d in zip(marks, draws[1:]):
        m[2] = d
    time.sleep(.5)
    enc, ack = trace(since)
    (out / (tag + ".json")).write_text(json.dumps(dict(samples=samples, marks=marks, enc=enc, ack=ack)))
    if not enc or not ack:
        raise Invalid("没有收到逐帧记录，这轮无效。")
    res = analyse(samples, marks, enc, ack)
    if sum(e[6] for e in enc) < 5e5 or not any("fps" in r for r in res if r["name"] == "scroll"):
        raise Invalid("画面没有传到 iPad（iFreeRDP 可能不在前台），这轮无效。")
    for r in res:
        print(tag + " " + " ".join("%s=%s" % kv for kv in r.items()), flush=True)
    return res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out", nargs="?"); ap.add_argument("--rounds", type=int, default=2)
    ap.add_argument("--load", type=int); ap.add_argument("--compare", nargs=2)
    a = ap.parse_args()
    if a.load is not None:
        return load(a.load)
    if a.compare:
        return compare(*(json.loads((Path(d) / "summary.json").read_text()) for d in a.compare))
    if not sock():
        sys.exit("需要恰好一个活动的 RDP 连接。请先用 iPad 连接，并保持 iFreeRDP 在前台。")
    out = Path(a.out); out.mkdir(parents=True)
    allr = []
    try:
        TRACE.touch()
        time.sleep(1)
        for i in range(a.rounds):
            for left in (1, 0):
                try:
                    allr.append(round_(out, "r%d" % (i + 1), i))
                    break
                except Invalid as e:
                    print("第 %d 次无效：%s" % (i + 1, e), flush=True)
                    if not left:
                        sys.exit("连续 2 次无效，停止测量。")
                    print("8 秒后重试。请保持 iFreeRDP 在前台、桌面解锁、测量窗口不被遮挡。", flush=True)
                    time.sleep(8)
            time.sleep(1.5)
    finally:
        TRACE.unlink(missing_ok=True)
        (out / "summary.json").write_text(json.dumps(allr, indent=1))


def compare(old, new):
    """每个参数是一个版本的结果，每次弹窗一个列表。"""
    get = lambda runs, names, k: [r[k] for run in runs for r in run if r["name"] in names and r.get(k) is not None]
    med = lambda runs, names, k: st.median(get(runs, names, k) or [float("nan")])
    hits = lambda runs: (sum(get(runs, BACK, "used")), len(get(runs, BACK, "used")))
    print("\n中位数，旧版 → 新版（link 是排队时线路送出的 MB/s）")
    for title, names, keys in (("切回看过的页面", BACK, ("KB", "first_ms", "sharp_ms", "search", "link", "rtt")),
                               ("第一次出现的页面", NEW, ("KB", "first_ms", "sharp_ms", "search", "link", "rtt")),
                               ("打字", ("type",), ("ack", "frame_KB", "qp", "rtt")),
                               ("滚动", ("scroll",), ("fps", "load_fps", "ack", "ack_p95", "frame_KB", "qp", "prep", "enc", "search", "rtt")),
                               ("拖动", ("drag",), ("fps", "ack", "ack_p95", "frame_KB", "qp", "rtt"))):
        print("  %s：" % title + "  ".join("%s %.4g→%.4g" % (k, med(old, names, k), med(new, names, k)) for k in keys))
    (h0, n0), (h1, n1) = hits(old), hits(new)
    print("  切回时认出来：旧版 %d/%d 次，新版 %d/%d 次" % (h0, n0, h1, n1))
    fps = med(new, ("scroll",), "fps")
    codecs = lambda runs: "、".join(sorted(set(get(runs, ("scroll",), "codec"))))
    print("  编码格式：%s → %s" % (codecs(old), codecs(new)))
    slow = (med(new, ("scroll",), "rtt") > 1.5 * med(old, ("scroll",), "rtt"))
    print("\n验收（最短往返 %.1f ms）" % new[-1][-1]["minrtt"])
    for name, ok, value in (
            ("切回时认出来，至少九成", n1 > 0 and h1 >= .9 * n1, "%d/%d 次" % (h1, n1)),
            ("切回的数据最多多两成", med(new, BACK, "KB") <= 1.2 * med(old, BACK, "KB"), "%.0f → %.0f KB" % (med(old, BACK, "KB"), med(new, BACK, "KB"))),
            ("滚动画质不低于 旧版", med(new, ("scroll",), "qp") <= med(old, ("scroll",), "qp") + 1, "QP %.0f → %.0f" % (med(old, ("scroll",), "qp"), med(new, ("scroll",), "qp"))),
            ("滚动每帧数据最多多一成半", med(new, ("scroll",), "frame_KB") <= 1.15 * med(old, ("scroll",), "frame_KB"), "%.1f → %.1f KB" % (med(old, ("scroll",), "frame_KB"), med(new, ("scroll",), "frame_KB"))),
            ("滚动帧率不低于 旧版 的九成", None if slow else fps >= .9 * med(old, ("scroll",), "fps"), "%.0f → %.0f fps" % (med(old, ("scroll",), "fps"), fps))):
        print("  %s  %s（%s）" % ("不判  " if ok is None else "达标  " if ok else "未达标", name, value))
    print("不判：两次测量之间网络明显变慢。")


if __name__ == "__main__":
    main()
