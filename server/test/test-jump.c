/* 虚拟时间仿真：滚动中不时大跳，内核的速率样本停在很久以前的突发速度上。核对大跳后的大帧，以及补清晰的时间。
 * 帧大小的真值按实测：整屏新文字 QP18 每像素 0.2 字节；画质比上一帧高时，移动的内容要补细节。
 * 用 -DOLD 和旧控制器一起编译可以对比。用法：test-jump */
#include "grd-rdp-frame-governor.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef OLD
#define CHOOSE(g, n, c, w, t, d) grd_rdp_frame_governor_choose_qp (g, n, c, t, (w) >= (c) / 2 && (c), d)
#define NOTE(g, n, c, w, t, b, q) grd_rdp_frame_governor_note_frame (g, n, c, t, (w) >= (c) / 2 && (c), b, q)
#define TRACK(w, n, c, b) grd_rdp_frame_window_track (w, n, c)
#define RATE(w)
#else
#define CHOOSE grd_rdp_frame_governor_choose_qp
#define NOTE grd_rdp_frame_governor_note_frame
#define TRACK grd_rdp_frame_window_track
#define RATE(w) .transfer_rate = (w).transfer_rate,
#endif
typedef struct { const char *name; double Bps, seen, rtt, client; double jump, jump_every, stall; } Case;
typedef struct { double max_kb, p95, med, fps, qp, sharp, late_qp, cap; } Res;
static int cmp (const void *a, const void *b) { double x = *(double *) a, y = *(double *) b; return (x > y) - (x < y); }
static Res run (const Case *c, int trace)
{
  enum { N = 14000 }; const uint32_t T = 5680000, A = 3920000; GrdRdpFrameGovernor g = { 0 }; GrdRdpFrameWindow w = { 0 };
  static double end[N], sent[N], ackt[N], delays[N], hist[N]; int n = 0, acked = 0, nd = 0, frames = 0, late = 0; double wr = 0, dl = 0, last = 0, srtt = c->rtt, next_jump = 2.6, free_t = 0; Res r = { .sharp = -1 }; unsigned seed = 3;
  for (int i = 0; i < N; i++)
    {
      double t = i / 1000., C = c->stall && fmod (t, 3) < c->stall ? 0 : c->Bps; int moving = t >= 1.5 && t < 11; int64_t now = (int64_t) i * 1000 + 1;
      dl += fmin (wr - dl, C / 1000); hist[i] = dl; srtt += (c->rtt + (C ? (wr - dl) / C : .1) - srtt) * .02;
      for (int k = acked; k < n; k++) if (!ackt[k] && dl >= end[k] - 1) { double s = fmax (t + c->rtt / 2, free_t) + c->client; free_t = s; ackt[k] = s + c->rtt / 2; }
      while (acked < n && ackt[acked] && ackt[acked] <= t) { if (sent[acked] > 2.5 && sent[acked] < 11) delays[nd++] = (t - sent[acked]) * 1000; acked++; TRACK (&w, now, n - acked, 0); }
      int d = c->rtt * 1000; double ack = i >= d ? hist[i - d] : 0; int limit = w.size ? (int) w.size : 2;
      GrdRdpLinkSample s = { .now_us = now, .min_rtt_us = c->rtt * 1e6, .rtt_us = srtt * 1e6, .delivery_rate = c->seen, .app_limited = true, RATE (w) .queued_bytes = wr - ack, .unsent_bytes = fmax (0, wr - dl - 2 * c->Bps * c->rtt - 20000) };
      if (i % 3 || t - last < .0165) continue;
      if (moving || (t < 1.5 && i % 99 == 0))
        {
          int drained = grd_rdp_frame_governor_is_drained (&s); if (!grd_rdp_frame_governor_has_room (&g, &s, 0) || n - acked >= limit) continue;
          double moved = fmin (t - last, .5) * 1500; if (moving && t >= next_jump) { moved = c->jump * 2064 * (.8 + .4 * rand_r (&seed) / RAND_MAX); next_jump = t + c->jump_every; }
          uint32_t area = moving ? A : T / 1000, fresh = moving ? A * fmin (1, moved / 2064) : 0; uint32_t old = g.picture_qp ? g.picture_qp : 18, qp = CHOOSE (&g, now, area, fresh, T, drained);
          double X = exp2 (-(double) qp / 12), P = exp2 (-(double) old / 12), full = .2 * exp2 (1.5), b = moving ? fresh * full * X + (area - fresh) * exp2 (-7) * X + (area - fresh) * full * fmax (0, X - P) : 3000; b *= .9 + .2 * rand_r (&seed) / RAND_MAX;
          if (moving) { r.max_kb = fmax (r.max_kb, b / 1024); if (t > 2.5) { frames++; r.qp += qp; } if (trace && b > 1.5e5) printf ("  %.2f 秒 新内容 %3.0f%% QP%u→%u %4.0f KB 估计 %.1f MB/s\n", t, 100. * fresh / area, old, qp, b / 1024, g.capacity / 1e6); }
          NOTE (&g, now, area, fresh, T, b, qp); wr += b; end[n] = wr; sent[n] = t; ackt[n++] = 0; TRACK (&w, now, n - acked, b); last = t; r.cap = g.capacity / 1e6;
        }
      else if (t > 11 && grd_rdp_frame_governor_is_coarse (&g) && grd_rdp_frame_governor_is_drained (&s) && now >= grd_rdp_frame_governor_get_sharpen_time (&g))
        { uint32_t old = g.picture_qp, qp = CHOOSE (&g, now, 0, 0, T, true); double b = A * .2 * exp2 (1.5) * (exp2 (-(double) qp / 12) - exp2 (-(double) old / 12)); NOTE (&g, now, 0, 0, T, b, qp); wr += b; end[n] = wr; sent[n] = t; ackt[n++] = 0; TRACK (&w, now, n - acked, b); last = t; if (!grd_rdp_frame_governor_is_coarse (&g)) r.sharp = (t - 11 + b / c->Bps + c->rtt) * 1000; }
    }
  qsort (delays, nd, 8, cmp); r.med = delays[nd / 2]; r.p95 = delays[nd * 95 / 100]; r.fps = frames / 8.5; r.qp /= frames; (void) late; if (r.sharp < 0) r.sharp = 0; return r;
}
int main (int argc, char **argv)
{
  const Case c[] = {
    { "实际 2，估 7，大跳", 2e6, 7e6, .02, .02, 1, .6, 0 }, { "实际 2，估 7，四分之一新内容", 2e6, 7e6, .02, .02, .25, .3, 0 }, { "实际 4，估 8.7，大跳", 4e6, 8.7e6, .02, .02, 1, .6, 0 },
    { "实际 4，估 8.7，偶尔卡 0.3 秒", 4e6, 8.7e6, .02, .02, 1, 1.2, .3 }, { "局域网 80", 80e6, 80e6, .003, .012, 1, .6, 0 }, { "局域网 80，偶尔卡 0.1 秒", 80e6, 80e6, .003, .012, 1, .6, .1 } };
  for (unsigned i = 0; i < sizeof c / sizeof *c; i++)
    {
      Res r = run (&c[i], argc > 1); printf ("%-32s 最大 %4.0f KB  延迟 %3.0f/%3.0f ms  %4.1f fps  平均 QP %4.1f  停手后清晰 %4.0f ms  估计 %.1f MB/s\n", c[i].name, r.max_kb, r.med, r.p95, r.fps, r.qp, r.sharp, r.cap);
#ifndef OLD
      if (i < 2) assert (r.p95 < 260); if (i >= 4) assert (r.qp < 18.5);
#endif
    }
  puts ("PASS: 大跳"); return 0;
}
