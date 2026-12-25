/* 用已知位移的合成画面核对位移检测：准确率、误报、耗时。用法：test-motion page.gray [宽 高] */
#include "grd-rdp-motion.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>

#define PW 2752
#define PH 5712
static int W = 2752, H = 2112, V = 2064, fail;
static uint8_t *page, *cur, *last;
static GrdRdpMotionVector *vec;
typedef struct { int x0, y0, x1, y1, mx, my; } R;

/* 缓冲区两端紧贴不可访问的页，越界读立即崩溃；前后各测一次 */
static uint8_t *guarded (size_t n, int at_end)
{
  size_t p = 4096, m = (n + p - 1) / p * p;
  uint8_t *a = mmap (NULL, m + 2 * p, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  mprotect (a + p, m, PROT_READ | PROT_WRITE);
  return at_end ? a + p + m - n : a + p;
}
static double now (void) { struct timespec t; clock_gettime (CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static unsigned mix (unsigned v) { v ^= v >> 16; v *= 0x45d9f3bu; v ^= v >> 16; v *= 0x45d9f3bu; return v ^ v >> 16; }
static void put (uint8_t *d, R r, int px, int py) { if (r.x1 > W || r.y1 > V || py + r.y1 - r.y0 > PH) { fprintf (stderr, "测试画面越界\n"); exit (3); } for (int y = r.y0; y < r.y1; y++) memcpy (d + (size_t) y * W + r.x0, page + (size_t) (y - r.y0 + py) * PW + px, r.x1 - r.x0); }
static void video (uint8_t *d, R r, int t)
{
  for (int y = r.y0; y < r.y1; y++) for (int x = r.x0; x < r.x1; x++)
    d[(size_t) y * W + x] = 128 + 50 * sinf ((x + t * 9) * .006f) + 40 * sinf ((y - t * 5) * .009f + x * .002f) + (int) (mix (x / 2 + (y / 2) * 5003u + t * 97u) % 9) - 4;
}
static void noise (uint8_t *d, int n) { for (size_t i = 0; i < (size_t) W * V; i++) { int v = d[i] + (int) (rand () % (2 * n + 1)) - n; d[i] = v < 0 ? 0 : v > 255 ? 255 : v; } }

/* 跑两次：第一次没有历史，第二次有；min 为区域内部整块给对的最低比例 */
static void check (const char *name, const R *r, int n, double min, double max_ms)
{
  GrdRdpMotionSearch s = { 0 };
  GrdRdpMotionStats st;
  int cols = (W + 31) / 32, good = 0, total = 0, wrong = 0;
  double t[3];

  for (int k = 0; k < 3; k++) { double a = now (); if (k < 2) memset (&s, 0, sizeof s); grd_rdp_motion_search_run (&s, cur, last, W, H, vec, &st); t[k] = now () - a; }
  for (int i = 0; i < cols * (H / 32); i++)
    {
      int x = i % cols * 32, y = i / cols * 32, in = 0;

      for (int k = 0; k < n; k++)
        if (x >= r[k].x0 && y >= r[k].y0 && x + 32 <= r[k].x1 && y + 32 <= r[k].y1 &&
            x + r[k].mx >= r[k].x0 - 9999 && x + r[k].mx >= 0 && y + r[k].my >= 0 && x + 32 + r[k].mx <= W && y + 32 + r[k].my <= V)
          {
            /* 该块在上一帧确实有同样内容才算 */
            unsigned d = 0, z = 0;
            for (int j = 0; j < 32; j++) for (int q = 0; q < 32; q++) { size_t c = (size_t) (y + j) * W + x + q; d += abs (cur[c] - last[c + (long) r[k].my * W + r[k].mx]); z += abs (cur[c] - last[c]); }
            if (d < 3 * 1024 && z > 6 * 1024) { in = 1; total++; good += vec[i].x == r[k].mx && vec[i].y == r[k].my; }
          }
      if (!in && !n && (vec[i].x || vec[i].y)) wrong++;
    }
  {
    double p = total ? (double) good / total : 1;
    double ms = t[1] < t[2] ? t[1] : t[2];
    int ok = p >= min && ms <= max_ms;

    fail |= !ok;
    printf ("%s %s：给对 %.1f%%（%d 块）变化 %u 匹配 %u 主位移 %d,%d 误给 %d 用时 %.2f/%.2f ms\n", ok ? "PASS" : "FAIL", name, 100 * p, total, st.changed_blocks, st.matched_blocks, st.main_vector.x, st.main_vector.y, wrong, t[1], t[2]);
  }
}
static void base (void) { R all = { 0, 0, W, V, 0, 0 }; memset (cur, 0, (size_t) W * H); memset (last, 0, (size_t) W * H); put (cur, all, 0, 3000); put (last, all, 0, 3000); }

int main (int argc, char **argv)
{
  FILE *f = fopen (argv[1], "rb");
  static const int steps[] = { 1, 7, 31, 32, 61, 90, 130, 180, 240, 333, 480, 511, -45, -130, -300 };
  char name[99];

  if (argc > 3) { W = atoi (argv[2]); V = atoi (argv[3]); H = (V + 63) / 64 * 64; }
  page = malloc ((size_t) PW * PH); cur = guarded ((size_t) W * H, !getenv ("FRONT")); last = guarded ((size_t) W * H, !getenv ("FRONT")); vec = (void *) guarded (sizeof *vec * ((W + 31) / 32) * (H / 32), 1);
  if (!f || fread (page, PW, PH, f) != PH) return 2;
  for (int i = 0; i < (int) (sizeof steps / sizeof *steps); i++)
    {
      R r = { 0, 144, W, V, 0, steps[i] };
      base (); put (last, r, 0, 900); put (cur, r, 0, 900 + steps[i]);
      sprintf (name, "整页滚动 %d", steps[i]); check (name, &r, 1, .97, 3);
    }
  { R r = { 0, 144, W, V, 0, 130 }; base (); put (last, r, 0, 900); put (cur, r, 0, 1030); noise (cur, 2); check ("滚动 130 加噪声", &r, 1, .95, 5); }
  { R r = { 0, 144, W, V, 0, 130 }; base (); put (last, r, 0, 900); put (cur, r, 0, 1030);
    for (int y = 144; y < V; y++) for (int x = 0; x < W; x++) { size_t c = (size_t) y * W + x; int a = page[(size_t) (y - 144 + 1030) * PW + x], b = page[(size_t) (y - 144 + 1031) * PW + x]; cur[c] = (a * 9 + b) / 10; }
    check ("滚动 130.1（非整像素）", &r, 1, .8, 5); }
  for (int k = 0; k < 2; k++)
    { /* 2 倍放大的画面：行、列两两相同 */
      int d = k ? 31 : 130; R r = { 0, 144, W, V, 0, d }; base ();
      for (int y = 144; y < V; y++) for (int x = 0; x < W; x++) { size_t c = (size_t) y * W + x; last[c] = page[(size_t) ((y - 144) / 2 + 900) * PW + x / 2]; cur[c] = page[(size_t) ((y - 144 + d) / 2 + 900) * PW + x / 2]; }
      if (k) memcpy (cur + (size_t) (V - 40) * W, last + (size_t) (V - 40) * W, (size_t) 40 * W);
      check (k ? "2 倍放大内容滚动 31" : "2 倍放大内容滚动 130", &r, 1, .97, 3);
    }
  { R r = { 710, 203, 2611 < W ? 2611 : W, 1927 < V ? 1927 : V, 0, 130 }; base (); put (last, r, 0, 900); put (cur, r, 0, 1030); check ("窗口内滚动", &r, 1, .97, 3); }
  { R r = { 700, 500, 1180, 820, 0, 47 }; base (); put (last, r, 0, 900); put (cur, r, 0, 947); check ("小窗口滚动", &r, 1, .95, 3); }
  { R r[2] = { { 0, 144, 1500, V, 0, 130 }, { 1530, 144, W, V, 0, -61 } }; base (); put (last, r[0], 0, 900); put (cur, r[0], 0, 1030); put (last, r[1], 0, 1200); put (cur, r[1], 0, 1139); check ("两栏各自滚动", r, 2, .97, 3); }
  { R r = { 0, 144, W, V, 90, 0 }; int k = W > 2000 ? 600 : 100; r.x1 -= k; base (); put (last, r, 0, 900); put (cur, r, 90, 900); check ("横向滚动 90", &r, 1, .95, 4); }
  for (int d = 20; d < 330; d += 54)
    {
      R o = { 330, 310, 1370, 910, 0, 0 }, r = { 330 + d, 310 + d / 3, 1370 + d, 910 + d / 3, -d, -(d / 3) };
      base (); put (last, o, 200, 500); put (cur, r, 200, 500); sprintf (name, "拖动窗口 %d,%d", d, d / 3); check (name, &r, 1, .9, 4);
    }
  { /* 变速拖动：每帧位移都不同，看持续耗时 */
    GrdRdpMotionSearch q = { 0 }; GrdRdpMotionStats st; double sum = 0, max = 0; int px = 330, py = 310, k, hit = 0;
    for (k = 0; k < 30; k++)
      { int dx = 25 + (int) (18 * sin (k * .3)), dy = (int) (9 * cos (k * .4)); R o = { px, py, px + 700, py + 500, 0, 0 }, n = { px + dx, py + dy, px + dx + 700, py + dy + 500, 0, 0 }; double a;
        base (); put (last, o, 200, 500); put (cur, n, 200, 500); a = now (); grd_rdp_motion_search_run (&q, cur, last, W, H, vec, &st); a = now () - a; if (k) { sum += a; if (a > max) max = a; }
        hit += st.main_vector.x == -dx && st.main_vector.y == -dy; px += dx; py += dy; if (px + 760 > W) px = 330; }
    k = hit >= 28; fail |= !k; printf ("%s 变速拖动：%d/30 帧给对 用时平均 %.2f 最长 %.2f ms\n", k ? "PASS" : "FAIL", hit, sum / 29, max); }
  { R r = { 0, 0, W, V, 0, 0 }; base (); video (last, r, 0); video (cur, r, 1); check ("全屏视频", NULL, 0, 0, 5); }
  { base (); R r = { 0, 0, W, V, 0, 0 }; put (cur, r, 0, 577); check ("切换页面", NULL, 0, 0, 5); }
  { base (); check ("静止", NULL, 0, 0, 1); }
  { base (); R r = { 400, 640, 430, 680, 0, 0 }; put (cur, r, 50, 700); check ("打字", NULL, 0, 0, 1); }
  { /* 漏检保护：连续漏检才关闭，之后命中并过了间隔才打开；小变化不影响 */
    GrdRdpMotionGuard g = { 0 }; GrdRdpMotionStats bad = { 1000, 500, 10, { 0, 0 } }, good = { 1000, 500, 400, { 0, 9 } }, small = { 1000, 50, 0, { 0, 0 } };
    int64_t t = 1000000; int k, ok;
    for (k = 0; k < 500; k++) grd_rdp_motion_guard_update (&g, &small, t += 16000);
    for (k = 0; k < 44; k++) grd_rdp_motion_guard_update (&g, &bad, t += 16000);
    grd_rdp_motion_guard_update (&g, &good, t += 16000);
    for (k = 0; k < 44; k++) grd_rdp_motion_guard_update (&g, &bad, t += 16000);
    ok = !g.avoid_hints; grd_rdp_motion_guard_update (&g, &bad, t += 16000); ok &= g.avoid_hints;
    for (k = 0; k < 100; k++) grd_rdp_motion_guard_update (&g, &good, t += 16000);
    ok &= g.avoid_hints; t += 10000000; grd_rdp_motion_guard_update (&g, &good, t); ok &= !g.avoid_hints;
    for (k = 0; k < 100; k++) grd_rdp_motion_guard_update (&g, &bad, t += 16000);
    ok &= !g.avoid_hints; fail |= !ok; printf ("%s 漏检保护：连续漏检才关闭，有间隔限制\n", ok ? "PASS" : "FAIL"); }
  return fail;
}
