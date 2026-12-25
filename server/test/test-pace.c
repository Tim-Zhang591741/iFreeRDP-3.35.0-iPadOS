/* 虚拟时间仿真：滚动位移越大帧越大（编码器自己找不到位移时的正反馈），核对掉帧后能否恢复，以及在途帧数的取舍。
 * 用法：test-pace [v]，v 打印细节 */
#include "grd-rdp-frame-governor.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* rtt 秒，Bps 字节每秒，client 客户端解码到确认的秒数，serial 为 1 时客户端一次只处理一帧 */
typedef struct { const char *name; double Bps, rtt, client; int serial; double stall, jitter; int constrained; } Link;
typedef struct { double max_kb, fps, last_fps, delay, qp, kb, sharp; int window; } Res;
static int cmp (const void *a, const void *b) { double x = *(double *) a, y = *(double *) b; return (x > y) - (x < y); }

/* hints：编码器得到正确位移，大小几乎不随位移变化 */
/* split：区分新内容。位移超过 511 像素时提示失效，按实测整屏重发 */
static int split = 1;
static Res run (const Link *l, int adapt, int hints, double speed)
{
  enum { N = 9000 };
  GrdRdpFrameGovernor g = { .constrained_until_us = l->constrained ? 10000000 : 0 }; GrdRdpFrameWindow w = { 0 };
  static double end[N], sent[N], ackt[N], delays[N], hist[N]; static int big[N];
  int n = 0, acked = 0, frames = 0, late = 0, nd = 0, typing = 1; double wr = 0, dl = 0, last_frame = 0, client_free = 0, qpsum = 0, bytesum = 0, rate = l->Bps * .5, ldl = 0, srtt = l->rtt; int lim = 1, idle = 1; unsigned seed = 5; Res r = { 0 }; r.sharp = -1;

  for (int i = 0; i < N; i++)
    {
      /* 0-1.5 s 打字，1.5-6.5 s 滚动，之后停手；滚动开始 0.5 秒后线路卡住 stall 秒 */
      double t = i / 1000., C = (t > 2 && t < 2 + l->stall) || (l->jitter && fmod (t + .35, 1.1) < l->jitter) ? 0 : l->Bps; int moving = t >= 1.5 && t < 6.5, limit;
      typing = t < 1.5;
      dl += fmin (wr - dl, C / 1000); hist[i] = dl; idle |= wr - dl < 1;
      srtt += (l->rtt + (C > 0 ? (wr - dl) / C : .1) - srtt) * .02;
      if (i % 40 == 0) { if (dl > ldl) { rate = (dl - ldl) / .04; lim = idle; } ldl = dl; idle = 0; }
      for (int k = acked; k < n; k++)
        if (!ackt[k] && dl >= end[k] - 1) { double s = t + l->rtt / 2; if (l->serial) { s = fmax (s, client_free) + l->client; client_free = s; } else s += l->client; ackt[k] = s + l->rtt / 2; }
      while (acked < n && ackt[acked] && ackt[acked] <= t) { if (big[acked] && t > 2.5) delays[nd++] = (t - sent[acked]) * 1000; acked++; grd_rdp_frame_window_track (&w, (int64_t) i * 1000 + 1, n - acked, 0); }
      limit = adapt && w.size ? (int) w.size : 2;
      {
        int d = (int) (l->rtt * 1000); double ack = i >= d ? hist[i - d] : 0; int want = moving ? i % 17 == 0 || t - last_frame > .0167 : typing && i % 100 == 0;
        GrdRdpLinkSample s = { .now_us = (int64_t) i * 1000 + 1, .min_rtt_us = l->rtt * 1e6, .rtt_us = srtt * 1e6, .delivery_rate = rate, .app_limited = lim, .transfer_rate = w.transfer_rate, .queued_bytes = wr - ack, .unsent_bytes = fmax (0, wr - dl - 2 * C * l->rtt - 20000) };
        int drained = grd_rdp_frame_governor_is_drained (&s);
        if (i % 3 || t - last_frame < .008) continue;
        if (want && t - last_frame >= .0165)
          {
            uint32_t tot = 5680000, area = moving ? tot * 7 / 10 : tot / 1000, rq, qp; double d_px, kb;
            if (!grd_rdp_frame_governor_has_room (&g, &s, 0) || n - acked >= limit) continue;
            d_px = fmin (t - fmax (last_frame, 1.483), .35) * speed; int jump = moving && hints && d_px > 511; rq = grd_rdp_frame_governor_choose_qp (&g, s.now_us, area, jump && split ? area : 0, tot, drained); qp = rq ? rq : 20;
            kb = jump ? 785 * exp2 ((18. - qp) / 12) : moving ? (hints ? 30 + d_px * .25 : d_px < 32 ? 20 : fmin (500, 20 + (d_px - 32) * 4.5)) * exp2 ((24. - qp) / 12) : 3; kb *= .85 + .3 * rand_r (&seed) / RAND_MAX;
            if (t > 1.45 && t < 1.55) kb *= 1.;
            if (moving) r.max_kb = fmax (r.max_kb, kb);
            grd_rdp_frame_governor_note_frame (&g, s.now_us, area, jump && split ? area : 0, tot, kb * 1024, qp);
            wr += kb * 1024; end[n] = wr; sent[n] = t; ackt[n] = 0; big[n] = moving; n++; grd_rdp_frame_window_track (&w, s.now_us, n - acked, kb * 1024); last_frame = t;
            if (moving) { frames += t > 2.5; late += t > 4.5; if (t > 2.5) { qpsum += qp; bytesum += kb; } r.window = limit; }
          }
        else if (t > 6.5 && drained && grd_rdp_frame_governor_is_coarse (&g) && s.now_us >= grd_rdp_frame_governor_get_sharpen_time (&g))
          { uint32_t old = g.picture_qp, rq = grd_rdp_frame_governor_choose_qp (&g, s.now_us, 0, 0, 5680000, true); double kb = 1200 * (exp2 ((18. - rq) / 12) - exp2 ((18. - old) / 12)); assert (rq < old);
            grd_rdp_frame_governor_note_frame (&g, s.now_us, 0, 0, 5680000, kb * 1024, rq); wr += kb * 1024; end[n] = wr; sent[n] = t; ackt[n] = 0; big[n] = 0; n++; grd_rdp_frame_window_track (&w, s.now_us, n - acked, kb * 1024); last_frame = t; if (!grd_rdp_frame_governor_is_coarse (&g)) r.sharp = (t - 6.5) * 1000; }
      }
    }
  qsort (delays, nd, 8, cmp); r.fps = frames / 4.; r.last_fps = late / 2.; r.delay = nd ? delays[nd / 2] : 0; r.qp = qpsum / frames; r.kb = bytesum / frames; return r;
}
static Res show (const char *what, const Link *l, int a, int h, double v)
{
  Res r = run (l, a, h, v);
  printf ("%-20s %-26s %4.0f fps（最后 2 秒 %4.0f） 延迟 %3.0f ms  QP %4.1f  %4.0f KB/帧  %5.2f MB/s  窗口 %d  变清晰 %4.0f ms\n", l->name, what, r.fps, r.last_fps, r.delay, r.qp, r.kb, r.fps * r.kb / 1024, r.window, r.sharp);
  return r;
}
int main (void)
{
  const Link lan = { "局域网 2.65 MB/s", 2.65e6, .003, .012, 0, .25 }, wan = { "远程 3.6 MB/s", 3.6e6, .019, .030, 0, .25 }, far = { "长途 20 MB/s", 20e6, .060, .012, 0, 0 }, fast = { "局域网 80 MB/s", 80e6, .003, .012, 0, 0 }, slow = { "客户端 30 ms 一帧", 20e6, .003, .030, 1, 0 };
  Res a, b; setvbuf (stdout, NULL, _IOLBF, 0);
  a = show ("无提示，窗口 2", &lan, 0, 0, 2000); assert (a.last_fps >= 24 && a.delay < 90); b = show ("提示+窗口", &lan, 1, 1, 2000); assert (b.last_fps >= 42);
  a = show ("无提示，窗口 2", &wan, 0, 0, 2000); assert (a.last_fps >= 19 && a.delay < 110 && a.sharp < 400);
  b = show ("提示，窗口 2", &wan, 0, 1, 2000); b = show ("提示+窗口", &wan, 1, 1, 2000); assert (b.last_fps >= 45 && b.fps * b.kb < 3.1 * 1024);
  a = show ("提示，窗口 2", &far, 0, 1, 2000); b = show ("提示+窗口", &far, 1, 1, 2000); assert (b.fps > a.fps * 1.6 && b.delay < a.delay + 12);
  a = show ("提示，窗口 2", &fast, 0, 1, 2000); b = show ("提示+窗口", &fast, 1, 1, 2000); assert (b.delay < a.delay + 5 && b.fps > a.fps * .98);
  a = show ("提示，窗口 2", &slow, 0, 1, 2000); b = show ("提示+窗口", &slow, 1, 1, 2000); assert (b.delay < a.delay + 15);
  { const Link jit = { "远程 7.5 MB/s，抖动", 7.5e6, .019, .025, 0, 0, .09 }, busy = { "客户端 45 ms 一帧", 20e6, .019, .045, 1, 0 };
    a = show ("提示，窗口 2", &jit, 0, 1, 1800); b = show ("提示+窗口", &jit, 1, 1, 1800); assert (b.fps > a.fps * 1.45);
    a = show ("提示，窗口 2", &busy, 0, 1, 2000); b = show ("提示+窗口", &busy, 1, 1, 2000); assert (b.delay < a.delay * 1.25); }
  { const Link bad = { "远程 1.4 MB/s，卡 0.35 秒", 1.4e6, .019, .030, 0, .35, 0, 1 };
    split = 0; a = show ("大跳沿用滚动的画质", &bad, 1, 1, 1800); split = 1; b = show ("大跳按新内容处理", &bad, 1, 1, 1800); printf ("最大的一帧 %.0f → %.0f KB\n", a.max_kb, b.max_kb); assert (b.max_kb < a.max_kb / 2 && b.fps >= a.fps); }
  { GrdRdpFrameWindow w = { 0 }; int64_t t = 1; for (int i = 0; i < 50; i++) { grd_rdp_frame_window_track (&w, t, 1, 0); grd_rdp_frame_window_track (&w, t, 0, 0); t += 16000; } assert (w.size == 2);
    grd_rdp_frame_window_track (&w, t, 20, 0); grd_rdp_frame_window_track (&w, t, 21, 0); assert (w.n_frames <= 8); grd_rdp_frame_window_track (&w, t, 0, 0); assert (w.n_frames == 0 && w.size == 2); grd_rdp_frame_window_track (&w, t, 0, 0); }
  puts ("PASS: 掉帧后能恢复；长途放宽到 4 帧，客户端排队时退回 2 帧；确认暂停或清空时安全");
  return 0;
}
