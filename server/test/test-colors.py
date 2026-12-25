"""按 PTX 指令逐条执行颜色转换，与 .cu 源码（当 C++ 编译）的结果逐字节比较，再与 BT.709 公式比较。"""
import random, re, subprocess, sys
src, out = sys.argv[1], sys.argv[2]
W, H, AW, AH = 23, 14, 32, 64
random.seed(3)
px = [(random.randrange(256), random.randrange(256), random.randrange(256)) for _ in range(W * H)]
for i, c in enumerate([(255,)*3, (0,)*3, (255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 0), (0, 255, 255), (255, 0, 255)]):
    for d in (0, 1, W, W + 1): px[2 * i + d] = c          # 2x2 纯色块，r g b
mem = {}
SRC, DST = 1 << 20, 1 << 24
flat = bytearray()
for r, g, b in px: flat += bytes((b, g, r, 0xEE))
ptx = open(src + '/../data/grd-cuda-avc-utils_30.ptx').read()
NAME, TEN = 'convert_2x2_bgrx_area_to_yuv420_' + ('p010' if sys.argv[3:] == ['10'] else 'nv12'), sys.argv[3:] == ['10']
B = 2 if TEN else 1
body = ptx[ptx.index('.visible .entry ' + NAME):]
body = body[body.index('\n{') + 2:body.index('\n}')]
prog, labels = [], {}
for line in body.splitlines():
    line = line.split('//')[0].strip()
    if not line or line.startswith('.reg'): continue
    if line.endswith(':'): labels[line[:-1]] = len(prog); continue
    m = re.match(r'(?:@(%p\d+) )?([\w.]+)\s*(.*);$', line)
    prog.append((m[1], m[2], [a.strip() for a in re.split(r',\s*(?![^\[]*\])', m[3])] if m[3] else []))
bits = {'u8': 8, 's8': 8, 'u16': 16, 's16': 16, 'b16': 16, 'u32': 32, 's32': 32, 'b32': 32, 'u64': 64, 's64': 64, 'b64': 64}
params = [DST, SRC, W, H, AW, AH, AW]
def run(cx, cy, tx, ty):
    R = {'%ctaid.x': cx, '%ctaid.y': cy, '%tid.x': tx, '%tid.y': ty, '%ntid.x': 16, '%ntid.y': 16}
    val = lambda a: R[a] if a.startswith('%') else int(a, 0)
    pc = n = 0
    while True:
        n += 1; assert n < 500
        pred, op, a = prog[pc]; pc += 1
        if pred and not R[pred]: continue
        o = op.split('.'); t = o[-1]; m = (1 << bits.get(t, 64)) - 1
        if o[0] == 'ret': return
        if o[0] == 'bra': pc = labels[a[-1]]; continue
        if o[0] == 'ld' and o[1] == 'param': R[a[0]] = params[int(re.search(r'param_(\d)', a[1])[1])] & m; continue
        if o[1:2] == ['global'] and o[0] in ('ld', 'st'):
            ref = a[1] if o[0] == 'ld' else a[0]
            q = re.match(r'\[(%rd\d+)(?:\+(\d+))?\]', ref); addr = R[q[1]] + int(q[2] or 0)
            if o[0] == 'ld':
                i = addr - SRC; assert 0 <= i <= len(flat) - 4 and i % 4 == 0
                R[a[0]] = int.from_bytes(flat[i:i + 4], 'little')
            else:
                k = (addr - DST) // B; assert t == 'u%d' % (8 * B) and (addr - DST) % B == 0 and 0 <= k < AW * AH * 3 // 2 and addr not in written; written.add(addr); mem[k] = val(a[1]) & ((1 << 8 * B) - 1)
            continue
        if o[0] == 'setp': x, y = val(a[1]) & m, val(a[2]) & m; assert o[1] == 'ge'; R[a[0]] = x >= y; continue
        if op == 'or.pred': R[a[0]] = R[a[1]] or R[a[2]]; continue
        if o[0] == 'cvta': R[a[0]] = R[a[1]]; continue
        if o[0] == 'cvt': R[a[0]] = val(a[1]) & ((1 << min(bits[o[1]], bits[o[2]])) - 1); continue
        v = [val(x) for x in a[1:]]
        sg = lambda x: x - (1 << bits[t]) if t[0] == 's' and x & (1 << bits[t] - 1) else x
        if o[0] == 'mov': r = v[0]
        elif o[0] == 'add': r = v[0] + v[1]
        elif o[0] == 'and': r = v[0] & v[1]
        elif o[0] == 'or': r = v[0] | v[1]
        elif o[0] == 'shl': r = v[0] << v[1]
        elif o[0] == 'shr': assert t[0] == 'u'; r = (v[0] & m) >> v[1]
        elif o[0] == 'min': r = min(v[0] & m, v[1] & m)
        elif o[0] == 'bfe': r = (v[0] >> v[1]) & ((1 << v[2]) - 1)
        elif op == 'mul.wide.u32': r = (v[0] & m) * (v[1] & m); m = (1 << 64) - 1
        elif o[:2] == ['mul', 'lo']: r = sg(v[0] & m) * sg(v[1] & m)
        elif o[:2] == ['mad', 'lo']: r = sg(v[0] & m) * sg(v[1] & m) + v[2]
        else: raise SystemExit('未知指令 ' + op)
        R[a[0]] = r & m
written = set()
for cy in range(AH // 32):
    for cx in range(AW // 32):
        for ty in range(16):
            for tx in range(16): run(cx, cy, tx, ty)
assert len(mem) == AW * AH * 3 // 2
got = [mem[i] for i in range(len(mem))]
cu = open(src + '/grd-cuda-avc-utils.cu').read().replace('extern "C"\n{', '')
open(out + '/kernel.h', 'w').write(cu[:cu.rindex('}')])
open(out + '/colors.c', 'w').write('''#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define __device__ static
#define __global__
static struct D{unsigned x,y;} blockIdx,blockDim={16,16},threadIdx;
#include "kernel.h"
int main(){static uint8_t src[%d*%d*4];static SAMPLE dst[%d*%d*3/2];if(fread(src,1,sizeof src,stdin)!=sizeof src)return 2;
for(blockIdx.y=0;blockIdx.y<%d;blockIdx.y++)for(blockIdx.x=0;blockIdx.x<%d;blockIdx.x++)for(threadIdx.y=0;threadIdx.y<16;threadIdx.y++)for(threadIdx.x=0;threadIdx.x<16;threadIdx.x++)
KERNEL(dst,(uint32_t*)src,%d,%d,%d,%d,%d);fwrite(dst,1,sizeof dst,stdout);}''' % (W, H, AW, AH, AH // 32, AW // 32, W, H, AW, AH, AW))
subprocess.run(['gcc', '-w', '-fsanitize=undefined', '-fsanitize-trap=undefined', '-DKERNEL=' + NAME, '-DSAMPLE=uint%d_t' % (8 * B), out + '/colors.c', '-o', out + '/colors'], check=True)
ref = subprocess.run([out + '/colors'], input=bytes(flat), stdout=subprocess.PIPE, check=True).stdout
ref = [int.from_bytes(ref[i:i + B], 'little') for i in range(0, len(ref), B)]
assert got == ref, next((i, got[i], ref[i]) for i in range(len(got)) if got[i] != ref[i])
print('PASS PTX 与 .cu 源码逐字节一致')
if TEN:
    assert all(v & 63 == 0 for v in got); got = [v / 64 * 255 / 1023 for v in got]
LIMIT = .52 * (255 / 1023 if TEN else 1)
MID = 512 * 255 / 1023 if TEN else 128
worst = 0
for i, (r, g, b) in enumerate(px):
    y = .2126 * r + .7152 * g + .0722 * b
    worst = max(worst, abs(got[i // W * AW + i % W] - y))
assert worst < LIMIT, worst
for n in range(H // 2):
    for k in range(W // 2):
        s = [sum(px[(2 * n + j) * W + 2 * k + i][c] for i in (0, 1) for j in (0, 1)) / 4 for c in range(3)]
        y = .2126 * s[0] + .7152 * s[1] + .0722 * s[2]
        for q, e in ((0, min(255, MID + (s[2] - y) / 1.8556)), (1, min(255, MID + (s[0] - y) / 1.5748))):
            assert abs(got[AH * AW + n * AW + 2 * k + q] - e) < LIMIT
assert got[0] == 255 and got[AW * AH] == got[AW * AH + 1] == MID
print('PASS %s 白色没有偏色，亮度和颜色误差都不超过 %.2f 级（按 8 位算）' % ('10 位' if TEN else '8 位', LIMIT))
