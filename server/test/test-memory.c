/* 窗口来回切换时，记 6 张比 4 张多命中多少；每次存放的编号必须在范围内 */
#include "grd-rdp-motion.h"
#include "grd-rdp-picture-memory.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define W 2752
#define H 2112
#define N 8
static uint8_t *win[N], *now;
static double ms (void) { struct timespec t; clock_gettime (CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static double run (int places, int windows, double *slowest)
{
  GrdRdpPictureMemory m; int64_t t = 1; int hits = 0, total = 0, cur = 0; uint32_t blocks = W / 32 * (H / 32);
  grd_rdp_picture_memory_init (&m, places); srand (7);
  for (int i = 0; i < 160; i++)
    {
      int next = rand () % (windows - 1), found, place; double a;
      if (next >= cur) next++;
      cur = next; memcpy (now, win[cur], W * H); memset (now + 40 * W + 32 * (i % 60), i, 32); /* a clock */
      a = ms (); found = grd_rdp_picture_memory_find (&m, now, W, H, blocks + 1); a = ms () - a; if (a > *slowest) *slowest = a;
      if (found >= 0 && memcmp (m.pictures[found].luma + 64 * W, now + 64 * W, (H - 64) * W)) found = -1;
      assert (found < places); t += 3000000;
      if (i >= 40) { total++; hits += found >= 0; }
      grd_rdp_picture_memory_note_change (&m, t, found, blocks, found < 0 ? blocks : 1, blocks);
      if (found >= 0) continue;
      t += 2000000; place = grd_rdp_picture_memory_choose_place (&m, t, now, W, H);
      if (place >= 0) { assert (place < places); grd_rdp_picture_memory_store (&m, t, place, now, W, H); }
    }
  grd_rdp_picture_memory_clear (&m); assert (m.n_pictures == places && !m.pictures[0].luma);
  return 100. * hits / total;
}
int main (void)
{
  now = malloc (W * H);
  for (int i = 0; i < N; i++) { win[i] = malloc (W * H); srand (i + 1); for (int k = 0; k < W * H; k++) win[i][k] = rand (); }
  for (int n = 4; n <= N; n++)
    {
      double s4 = 0, s6 = 0, a = run (4, n, &s4), b = run (6, n, &s6);
      printf ("%d 个窗口随机切换：命中 4 张 %.0f%%，6 张 %.0f%%；查找最慢 %.2f / %.2f ms\n", n, a, b, s4, s6);
      assert (b >= a && (n > 6 || b == 100));
    }
  puts ("PASS: 六张画面记忆，编号不越界，窗口不超过六个时全部命中"); return 0;
}
