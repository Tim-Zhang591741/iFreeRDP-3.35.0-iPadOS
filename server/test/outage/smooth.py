# 网络恢复后多久第一次有画面、多久不再有 0.3 秒以上的停顿：smooth.py 名字前缀
import glob, re, sys, statistics as st
from collections import defaultdict
def t(s): h, m, x = s.split(':'); return int(h)*3600 + int(m)*60 + float(x)
g = defaultdict(list)
for d in sorted(glob.glob(f'out/{sys.argv[1]}-*')):
    _, k, c, i = d.split('/')[1].split('-')
    try: up = t(re.search(r'恢复 (\S+)', open(d + '/log.cut').read())[1]); log = open(d + '/log').read()
    except Exception: g[float(c), k].append(('无效',)*2); continue
    e = [t(x) - up for x in re.findall(r'恢复于 (\S+)', log)]; e = [x for x in e if x > 0]
    g[float(c), k].append(('掉线',)*2 if '断线' in log else (round(e[0], 2), round(e[-1], 2)) if e else ('无停顿',)*2)
for (c, k), v in sorted(g.items()): print(f'断 {c:>4} s {k:5} 首张 {[x[0] for x in v]}  流畅 {[x[1] for x in v]}')
