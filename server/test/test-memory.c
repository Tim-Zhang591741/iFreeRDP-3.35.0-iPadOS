/* 窗口来回切换时，记 6 张比 4 张多命中多少；每次存放的编号必须在范围内 */
#include "motion-cpu.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define W 2752
#define H 2112
#define N 8
static uint8_t *win[N], *now;
static double run (int places, int windows)
{
  GrdRdpPictureMemory m; int64_t t = 1; int hits = 0, total = 0, cur = 0; uint32_t blocks = W / 32 * (H / 32);
  GrdRdpMotionCuda *c = grd_rdp_motion_cuda_new (NULL, NULL, W, H); uint32_t n[GRD_RDP_MAX_REMEMBERED_PICTURES];
  uint8_t *stored[N] = { 0 }; for (int i = 0; i < places; i++) stored[i] = malloc (W * H);
  grd_rdp_picture_memory_init (&m, places); srand (7);
  for (int i = 0; i < 160; i++)
    {
      int next = rand () % (windows - 1), found, place;
      if (next >= cur) next++;
      cur = next; memcpy (now, win[cur], W * H); memset (now + 40 * W + 32 * (i % 60), i, 32); /* a clock */
      grd_rdp_motion_cuda_take_frame (c, (CUdeviceptr) now, 0); grd_rdp_motion_cuda_compare_pictures (c, n); found = grd_rdp_picture_memory_find (&m, n, blocks + 1);
      if (found >= 0 && memcmp (stored[found] + 64 * W, now + 64 * W, (H - 64) * W)) found = -1;
      assert (found < places); t += 3000000;
      if (i >= 40) { total++; hits += found >= 0; }
      grd_rdp_picture_memory_note_change (&m, t, found, blocks, found < 0 ? blocks : 1, blocks);
      if (found >= 0) continue;
      t += 2000000; assert (grd_rdp_picture_memory_may_store (&m, t)); place = grd_rdp_picture_memory_choose_place (&m, t, n, blocks);
      if (place >= 0) { assert (place < places); grd_rdp_motion_cuda_store_picture (c, place); memcpy (stored[place], now, W * H); grd_rdp_picture_memory_note_stored (&m, t, place); assert (!grd_rdp_picture_memory_may_store (&m, t + 2000000)); }
    }
  grd_rdp_motion_cuda_free (c); for (int i = 0; i < places; i++) free (stored[i]);
  return 100. * hits / total;
}
int main (void)
{
  now = malloc (W * H);
  for (int i = 0; i < N; i++) { win[i] = malloc (W * H); srand (i + 1); for (int k = 0; k < W * H; k++) win[i][k] = rand (); }
  for (int n = 4; n <= N; n++)
    {
      double a = run (4, n), b = run (6, n);
      printf ("%d 个窗口随机切换：命中 4 张 %.0f%%，6 张 %.0f%%\n", n, a, b);
      assert (b >= a && (n > 6 || b == 100));
    }
  puts ("PASS: 六张画面记忆，编号不越界，窗口不超过六个时全部命中"); return 0;
}
