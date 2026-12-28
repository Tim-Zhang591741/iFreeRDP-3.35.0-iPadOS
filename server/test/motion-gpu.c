/* 显卡版位移检测与原来的处理器版（motion-old.c）逐项比较，并比较耗时；画面记忆的比较与逐行比较核对。
 * 用法：motion-gpu page.gray 种子 帧数 [宽 高] [间隔 us]，给了间隔才报告耗时 */
#include "grd-rdp-motion-cuda.h"
#include "motion-old.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#define PW 2752
#define PH 5712
static int W = 2752, H = 2112;
static uint8_t *page;
static double now (void) { struct timespec t; clock_gettime (CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static void put (uint8_t *d, int x0, int y0, int x1, int y1, int px, int py)
{ if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > W) x1 = W; if (y1 > H) y1 = H; for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) d[(size_t) y * W + x] = page[(size_t) ((y - y0 + py) % PH + PH) % PH * PW + ((x - x0 + px) % PW + PW) % PW]; }
static int cmp (const void *a, const void *b) { double d = *(double *) a - *(double *) b; return d < 0 ? -1 : d > 0; }
static void stat_ (const char *n, double *t, int k) { if (!k) return; qsort (t, k, sizeof *t, cmp); printf ("  %-22s 中位 %.3f  95%% %.3f  最长 %.3f ms（%d 帧）\n", n, t[k / 2], t[(int) (k * .95)], t[k - 1], k); }
int main (int argc, char **argv)
{
  FILE *f = fopen (argv[1], "rb"); int seed = atoi (argv[2]), n = atoi (argv[3]), gap = 0, bad = 0; CudaFunctions *cu = NULL; CUdevice dev; CUcontext ctx; CUstream st; CUmodule mod; GrdRdpMotionCudaKernels k; GrdRdpMotionCuda *mc;
  if (argc > 5) { W = atoi (argv[4]); H = (atoi (argv[5]) + 63) / 64 * 64; W = (W + 15) / 16 * 16; } if (argc > 6) gap = atoi (argv[6]);
  page = malloc ((size_t) PW * PH); if (!f || fread (page, PW, PH, f) != PH) return 2;
  cuda_load_functions (&cu, NULL); cu->cuInit (0); cu->cuDeviceGet (&dev, 0); cu->cuCtxCreate (&ctx, 0, dev); cu->cuStreamCreate (&st, 1);
  if (!grd_rdp_motion_cuda_load_kernels (cu, &mod, &k) || !(mc = grd_rdp_motion_cuda_new (cu, &k, W, H))) return 3;
  size_t N = (size_t) W * H; int blocks = (W + 31) / 32 * (H / 32); uint8_t *cur = malloc (N + 64), *last = malloc (N + 64), *host; CUdeviceptr src; cu->cuMemAlloc (&src, N); cu->cuMemHostAlloc ((void **) &host, N, 0);
  GrdRdpMotionVector *v0 = calloc (blocks, 4), *v1 = calloc (blocks, 4); GrdRdpMotionSearch s0 = { 0 }, s1 = { 0 }; GrdRdpMotionStats t0, t1;
  enum { SMALL, SCROLL, SIDE, DRAG, NEW, NOISE, ODD, KINDS }; static const char *names[] = { "打字、小变化", "上下滚动", "左右滚动", "拖动窗口", "新页面", "滚动加噪声", "两栏、杂乱" };
  double *tc[KINDS], *tg[KINDS], *tcopy = calloc (n, 8), *tm = calloc (n, 8); int nm = 0, c[KINDS] = { 0 }; for (int i = 0; i < KINDS; i++) { tc[i] = calloc (n, 8); tg[i] = calloc (n, 8); }
  srand (seed); int sy = 900, sx = 0, wx = 300, wy = 300, vel = 40, kind = 0, bg = 0; uint8_t *frame = malloc (N);
  put (frame, 0, 0, W, H, 0, sy); memset (frame + (size_t) (H - 48) * W, 0, (size_t) 48 * W);
  for (int i = -1; i < n; i++)
    {
      if (i >= 0)
        { if (i % 12 == 0) { kind = rand () % KINDS; vel = (rand () % 2 ? 1 : -1) * (rand () % 4 ? rand () % 160 + 1 : rand () % 700 + 1); }
          memcpy (last, frame, N);
          switch (kind)
            {
            case SMALL: put (frame, rand () % W, rand () % (H - 80), W, 0, 0, 0); { int x = rand () % (W - 40), y = rand () % (H - 100); put (frame, x, y, x + rand () % 40, y + rand () % 40, rand () % 900, rand () % 900); } break;
            case SCROLL: sy += vel; put (frame, 0, 144, W, H - 48, sx, sy); break;
            case SIDE: sx += vel; put (frame, 200, 144, W, H - 48, sx, sy); break;
            case DRAG: put (frame, 0, 0, W, H - 48, bg, 3000); wx += vel / 3 + rand () % 9; wy += vel / 9 + rand () % 5; if (wx > W - 700 || wx < 0) wx = 100; if (wy > H - 600 || wy < 0) wy = 100; put (frame, wx, wy, wx + 700, wy + 500, 200, 500); break;
            case NEW: put (frame, 0, 0, W, H - 48, rand () % PW, rand () % PH); break;
            case NOISE: sy += vel; put (frame, 0, 144, W, H - 48, sx, sy); for (size_t q = 144 * W; q < N - 48 * W; q++) { int z = frame[q] + rand () % 5 - 2; frame[q] = z < 0 ? 0 : z > 255 ? 255 : z; } break;
            case ODD: sy += vel; put (frame, 0, 100, W / 2, H - 48, 0, sy); put (frame, W / 2 + 7, 60, W, H - 200, 300, sy / 2 + 500); { int x = rand () % W, y = rand () % H; for (int q = 0; q < 90; q++) if ((size_t) (y + q) * W + x < N) frame[(size_t) (y + q) * W + x] = rand (); } break;
            } }
      memcpy (cur, frame, N); memcpy (host, frame, N); cu->cuMemcpyHtoDAsync (src, host, N, st); cu->cuStreamSynchronize (st); if (gap) usleep (gap);
      double t = now (); if (!grd_rdp_motion_cuda_take_frame (mc, src, st)) return 4; cu->cuStreamSynchronize (st);
      if (i >= 0)
        {
          if (!grd_rdp_motion_search_run (&s1, &grd_rdp_motion_cuda_backend, mc, W, H, v1, &t1)) return 4;
          tg[kind][c[kind]] = now () - t;
          t = now (); cu->cuMemcpyDtoHAsync (host, src, N, st); cu->cuStreamSynchronize (st); tcopy[i] = now () - t;
          t = now (); old_grd_rdp_motion_search_run (&s0, cur, last, W, H, v0, &t0); tc[kind][c[kind]++] = now () - t + tcopy[i];
          if (memcmp (v0, v1, blocks * 4) || memcmp (&t0, &t1, sizeof t0) || s0.n_last_vectors != s1.n_last_vectors || s0.n_misses != s1.n_misses || memcmp (s0.last_vectors, s1.last_vectors, 4 * s0.n_last_vectors))
            { if (!bad++) printf ("不同：第 %d 帧 %s 变化 %u/%u 匹配 %u/%u 位移 %d,%d/%d,%d\n", i, names[kind], t0.changed_blocks, t1.changed_blocks, t0.matched_blocks, t1.matched_blocks, t0.main_vector.x, t0.main_vector.y, t1.main_vector.x, t1.main_vector.y); s1 = s0; }
          if (i % 5 == 0)
            { /* 画面记忆：存在哪些编号里就只比较哪些 */
              static uint8_t *kept[GRD_RDP_MAX_REMEMBERED_PICTURES]; uint32_t got[GRD_RDP_MAX_REMEMBERED_PICTURES]; int place = rand () % GRD_RDP_MAX_REMEMBERED_PICTURES; double t2 = now ();
              if (!grd_rdp_motion_cuda_compare_pictures (mc, got)) return 4;
              tm[nm++] = now () - t2;
              for (int p = 0; p < GRD_RDP_MAX_REMEMBERED_PICTURES; p++)
                { uint32_t want = kept[p] ? 0 : UINT32_MAX; if (kept[p]) for (int b = 0; b < blocks; b++) { int bx = b % ((W + 31) / 32) * 32, by = b / ((W + 31) / 32) * 32, d = 0; for (int r = 3; r < 32; r += 8) { size_t o = (size_t) (by + r) * W + bx; d |= memcmp (cur + o, kept[p] + o, W - bx < 32 ? W - bx : 32) != 0; } want += d; }
                  if (want != got[p] && !bad++) printf ("不同：第 %d 帧，第 %d 张记忆 %u/%u\n", i, p, want, got[p]); }
              if (!grd_rdp_motion_cuda_store_picture (mc, place)) return 4;
              if (!kept[place]) kept[place] = malloc (N);
              memcpy (kept[place], cur, N);
            }
        }
      grd_rdp_motion_cuda_finish_frame (mc);
    }
  if (gap) { stat_ ("复制到内存", tcopy, n); stat_ ("与六张记忆比较", tm, nm); for (int i = 0; i < KINDS; i++) { printf ("%s\n", names[i]); stat_ ("现在（含复制）", tc[i], c[i]); stat_ ("显卡", tg[i], c[i]); } }
  printf ("%s %dx%d 种子 %d：%d 帧，不同 %d\n", bad ? "FAIL" : "PASS", W, H, seed, n, bad);
  grd_rdp_motion_cuda_free (mc); return bad != 0;
}
