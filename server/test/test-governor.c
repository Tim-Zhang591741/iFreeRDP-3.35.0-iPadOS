#ifndef RTT
#define RTT .rtt_us = srtt * 1e6,
#endif
/* 虚拟时间模拟瓶颈链路，用真实控制器对比 V3、只限制积压、两项全开。
 * 编码器模型：帧大小 = full * 2^((18-QP)/half)，逐帧随机起伏；补清晰的大小按两档 QP 之差计算。
 * V3 的 QP 取实测规律：开始 5 帧 15，之后每帧 +1 直到 30。每帧编码与发送 10 ms，客户端解码后 10 ms 才确认。
 * 前两种链路按 V3.5 首次真机 A/B 校准。 */
#include "grd-rdp-frame-governor.h"
/* 大多数用例没有新内容 */
#define grd_rdp_frame_governor_choose_qp(g, n, c, t, d) (grd_rdp_frame_governor_choose_qp) (g, n, c, 0, t, d)
#define grd_rdp_frame_governor_note_frame(g, n, c, t, b, q, f) (grd_rdp_frame_governor_note_frame) (g, n, c, 0, t, b, q)
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct { const char *name; double Bps, Bps2, rtt, full_kb, half, stall; int mislead; double min_rtt, over, extra; } Link;
typedef struct { double med, p95, fps, qp, qp_max, sharp_ms, type_med, step_kb; int coarse_type, ended, was_coarse; } Res;
static int cmp (const void *a, const void *b) { double x = *(double *) a, y = *(double *) b; return (x > y) - (x < y); }
static Res run (const Link *l, int mode)
{
  enum { N = 14000 }; GrdRdpFrameGovernor g = { 0 }; Res r = { 0 }; unsigned seed = 11; static double hist[N]; static struct { double end, t; int large; } q[N]; static double lat[N], tl[N];
  int qh = 0, qt = 0, nl = 0, nt = 0, frames = 0, v3n = 0, large_seen = 0; double wr = 0, dl = 0, dr = l->Bps * .3, qpsum = 0, last_large = -1e9; r.sharp_ms = -1; int pend = 0; double pend_t = 0; double next_sharp = -1; double lastdl = 0, srtt = l->rtt; int idle = 1, lim = 1, wait_enc = 0; double wrote = 0, done = 0;
  /* 0-1 s 打字，1-5 s 滚动，5-7.5 s 停手，7.5-9 s 打字，9-12 s 拖动 */
  for (int i = 0; i < N; i++)
    {
      double t = i / 1000., C = t > 3 && l->Bps2 ? l->Bps2 : l->Bps; if (l->stall && fmod (t, 1) < l->stall) C = 0;
      if (wait_enc && !--wait_enc) { wr += wrote; q[qt - 1].end = wr; } dl += fmin (wr - dl, C / 1000); srtt += (l->rtt + (wr - dl > 30000 ? l->extra : 0) + (C > 0 ? (wr - dl) / C : .1) - srtt) * .02; hist[i] = dl; int d = (int) ((l->rtt + (wr - dl > 30000 ? l->extra : 0)) * 1000); double ack = i >= d ? hist[i - d] : 0; done = i >= d + 10 ? hist[i - d - 10] : 0;
      idle |= wr - dl < 1; if (i % 40 == 0) { if (dl > lastdl) { dr = (dl - lastdl) / .04; dr *= l->over ? l->over : 1; lim = idle && !l->mislead; } lastdl = dl; idle = 0; }
      while (qh < qt - !!wait_enc && q[qh].end <= done) { double x = (t - q[qh].t) * 1000; if (q[qh].large) lat[nl++] = x; else if (q[qh].t > 0) tl[nt++] = x; qh++; }
      double queued = wr - ack, unsent = fmax (0, wr - dl - 2 * C * l->rtt - 20000);
      GrdRdpLinkSample s = { .now_us = (int64_t) i * 1000 + 1, .min_rtt_us = (l->min_rtt ? l->min_rtt : l->rtt) * 1e6, RTT .delivery_rate = dr, .app_limited = lim, .queued_bytes = queued, .unsent_bytes = unsent };
      int mv = (t >= 1 && t < 5) || (t >= 9 && t < 12), ty = t < 1 || (t >= 7.5 && t < 9);
      if (mv ? i % 16 == 0 : ty && i % 100 == 0) { if (!pend) pend_t = t; else pend_t = t; pend = mv ? 2 : pend == 2 ? 2 : 1; }
      int infl = qt - qh, ok = 0; uint32_t tot = 5680000, area = pend == 2 ? tot / 4 : tot / 1000; double bytes; uint32_t rq = 0, qp;
      if (pend && i % 3 == 0 && !wait_enc)
        {
          int room = mode ? grd_rdp_frame_governor_has_room (&g, &s, 0) : unsent <= 65536; ok = room && infl < 2;
          if (ok)
            {
              if (mode == 2) rq = grd_rdp_frame_governor_choose_qp (&g, s.now_us, area, tot, grd_rdp_frame_governor_is_drained (&s));
              if (pend == 2) { if (t > 4.8 && t < 5.1) r.was_coarse = rq > 20; if (t - last_large > .5) v3n = 0; last_large = t; large_seen = 1; qp = rq ? rq : (uint32_t) fmin (30, 15 + fmax (0, ++v3n - 5)); bytes = l->full_kb * 1024 * exp2 ((18. - qp) / l->half) * (.8 + .4 * rand_r (&seed) / RAND_MAX); frames++; qpsum += qp; r.qp_max = fmax (r.qp_max, qp); }
              else { qp = rq ? rq : large_seen ? 24 : 16; bytes = 4000; if (mode == 2 && rq && rq < g.picture_qp) bytes += l->full_kb * 1024 * 4 * (exp2 ((18. - rq) / l->half) - exp2 ((18. - g.picture_qp) / l->half)); if (t > 8.6 && t < 9) r.coarse_type = fmax (r.coarse_type, qp); }
              if (mode == 2) { grd_rdp_frame_governor_note_frame (&g, s.now_us, area, tot, bytes, qp, rq); next_sharp = grd_rdp_frame_governor_is_coarse (&g) ? 0 : -1; }
              wrote = bytes + 1; wait_enc = 10; q[qt].end = 1e18; q[qt].t = pend_t - 0; q[qt++].large = pend == 2; pend = 0;
            }
        }
      if (mode == 2 && !pend && !wait_enc && next_sharp >= 0 && i % 10 == 0 && s.now_us >= grd_rdp_frame_governor_get_sharpen_time (&g) && grd_rdp_frame_governor_is_drained (&s))
        {
          uint32_t old = g.picture_qp; rq = grd_rdp_frame_governor_choose_qp (&g, s.now_us, 0, tot, true); assert (rq && rq < old);
          bytes = l->full_kb * 1024 * 4 * (exp2 ((18. - rq) / l->half) - exp2 ((18. - old) / l->half)); r.step_kb = fmax (r.step_kb, bytes / 1024);
          grd_rdp_frame_governor_note_frame (&g, s.now_us, 0, tot, bytes, rq, rq); wrote = bytes; wait_enc = 10; q[qt].end = 1e18; q[qt].t = -1; q[qt++].large = 0;
          if (!grd_rdp_frame_governor_is_coarse (&g)) { next_sharp = -1; if (r.sharp_ms < 0 && t > 5) r.sharp_ms = (t - 5) * 1000 + (wr + bytes - dl) / C * 1000 + l->rtt * 1000 + 20; }
        }
    }
  r.ended = mode != 2 || !grd_rdp_frame_governor_is_coarse (&g);
  qsort (lat, nl, 8, cmp); qsort (tl, nt, 8, cmp); r.med = lat[nl / 2]; r.p95 = lat[nl * 95 / 100]; r.type_med = tl[nt / 2]; r.fps = frames / 7.; r.qp = qpsum / frames; return r;
}
int main (void)
{
  const Link L[] = {
    { "实测广域网", 3.6e6, 0, .031, 710, 12, 0, 0, .019, 1.18, .030 }, { "同上，画面压缩慢", 3.6e6, 0, .031, 690, 15, 0, 0, .019, 1.18, .030 }, { "慢速 1 MB/s", 1e6, 0, .030, 690, 11, 0, 0 },
    { "中途降到 1.5 MB/s", 3.7e6, 1.5e6, .020, 690, 11, 0, 0 }, { "中途降到 0.5 MB/s", 3.7e6, .5e6, .020, 690, 11, 0, 0 }, { "中途升到 60 MB/s", 3.7e6, 60e6, .020, 690, 11, 0, 0 }, { "局域网 80 MB/s", 80e6, 0, .002, 690, 11, 0, 0 }, { "局域网，低速率样本", 80e6, 0, .002, 690, 11, 0, 1 },
    { "局域网，每秒卡 60 ms", 80e6, 0, .003, 690, 11, .06, 0 }, { "高速长途 40 MB/s", 40e6, 0, .100, 690, 11, 0, 0 } };
  for (unsigned i = 0; i < sizeof L / sizeof *L; i++)
    {
      Res r[3]; for (int m = 0; m < 3; m++) { r[m] = run (&L[i], m); printf ("%-22s %-6s 滚动延迟 %4.0f/%4.0f ms  %4.1f fps  QP %4.1f 最高 %2.0f  打字 %3.0f ms  变清晰 %4.0f ms  单步最大 %4.0f KB\n", m ? "" : L[i].name, m == 0 ? "V3" : m == 1 ? "限积压" : "全开", r[m].med, r[m].p95, r[m].fps, r[m].qp, r[m].qp_max, r[m].type_med, r[m].sharp_ms, r[m].step_kb); }
      /* 0.5 MB/s 时停手后的几秒内补不完，只看延迟和帧率 */ if (i != 4) assert (r[2].ended && r[2].coarse_type <= 20 && (r[2].sharp_ms > 0 || !r[2].was_coarse)); assert (r[1].med <= r[0].med + 5 && r[2].med <= r[0].med + 15 && r[2].type_med <= r[0].type_med + 5);
      if (i < 5) assert (r[2].med < r[0].med - 50 && r[2].p95 <= r[0].p95 && r[2].fps >= r[0].fps * .97);
      if (i >= 6) assert (r[2].qp <= r[0].qp && r[2].qp_max <= r[0].qp_max);
      if (i < 2) assert (r[2].sharp_ms < 1000);
    }
  puts ("PASS: 仿真");
  /* 边界 */
  GrdRdpFrameGovernor g = { 0 }; GrdRdpLinkSample s = { .now_us = 1000000, .min_rtt_us = 20000, .rtt_us = 20000, .queued_bytes = 10, .unsent_bytes = 65537 }; assert (!grd_rdp_frame_governor_has_room (&g, &s, false)); s.unsent_bytes = 0; assert (grd_rdp_frame_governor_has_room (&g, &s, false));
  assert (grd_rdp_frame_governor_choose_qp (&g, 1, 100, 100, true) == 18 && grd_rdp_frame_governor_choose_qp (&g, 1, 0, 100, true) == 18);
  { GrdRdpFrameGovernor h = { .capacity = 2e6, .constrained_until_us = INT64_MAX };
#define FIRST(new) (int) (grd_rdp_frame_governor_choose_qp) (&h, 1000000, 3920000, new ? 3920000 : 0, 5680000, false)
    assert (FIRST (true) == 18 && FIRST (false) == 18); (grd_rdp_frame_governor_note_frame) (&h, 1000000, 3920000, 0, 5680000, 1, 18); assert (!grd_rdp_frame_governor_is_coarse (&h) && FIRST (true) == 34 && FIRST (false) == 18); puts ("PASS: 首帧就是完整画质，不再交给编码器决定；拥塞时紧接的新内容先降后补"); }
  s.delivery_rate = 4000000; assert (grd_rdp_frame_governor_has_room (&g, &s, false) && g.queue_limit == 180000); assert (!grd_rdp_frame_governor_has_room (&g, &s, true));
  { GrdRdpFrameGovernor h = g; GrdRdpLinkSample u = s; u.rtt_us = 90000; u.queued_bytes = 400000; for (int i = 0; i < 200; i++) grd_rdp_frame_governor_has_room (&h, &u, false); assert (h.idle_rtt_us == 20000); u.queued_bytes = 0; u.rtt_us = 30000; for (int i = 0; i < 200; i++) grd_rdp_frame_governor_has_room (&h, &u, false); assert (h.queue_limit > 238000 && h.queue_limit <= 240000); u.rtt_us = 900000; for (int i = 0; i < 200; i++) grd_rdp_frame_governor_has_room (&h, &u, false); assert (h.queue_limit == 420000); } puts ("PASS: 上限按平时往返时间计算，不受排队影响，且有封顶");
  s.app_limited = true; s.delivery_rate = 1000; for (int i = 0; i < 100; i++) { s.now_us += 100000; grd_rdp_frame_governor_has_room (&g, &s, false); } assert (g.capacity == 4000000); puts ("PASS: 低速率样本不当作网速");
  { GrdRdpFrameGovernor h = g; GrdRdpLinkSample u = s; u.app_limited = false; u.delivery_rate = 120000; u.queued_bytes = 12000; for (int i = 0; i < 600; i++) { u.now_us += 500000; assert (grd_rdp_frame_governor_has_room (&h, &u, false)); } assert (h.capacity == 4000000);
    /* 恢复滑动：内核的旧数值还在，第一帧排队后只按实际经过的时间计入 */
    u.queued_bytes = 90000; for (int i = 0; i < 12; i++) { u.now_us += 3000; grd_rdp_frame_governor_has_room (&h, &u, false); } assert (h.capacity > 3.6e6);
    /* 线路真的变慢：持续排队一秒后跟着降下来 */
    for (int i = 0; i < 330; i++) { u.now_us += 3000; grd_rdp_frame_governor_has_room (&h, &u, false); } assert (h.capacity < 8e5); } puts ("PASS: 静止时小帧丢包得出的低速率不算数，排队时的低速率照常采用");
  assert (!g.constrained_until_us); s.queued_bytes = 500000; grd_rdp_frame_governor_has_room (&g, &s, false); s.queued_bytes = 0; s.now_us += 5000000; assert (grd_rdp_frame_governor_has_room (&g, &s, false) && !g.constrained_until_us); puts ("PASS: 过期的等待不算拥塞");
  s.queued_bytes = 500000; for (int i = 0; i < 12; i++) { s.now_us += 3000; grd_rdp_frame_governor_has_room (&g, &s, false); } assert (g.constrained_until_us > s.now_us);
  grd_rdp_frame_governor_note_frame (&g, s.now_us, 100, 100, 1, 20, 0); assert (!g.has_complexity); grd_rdp_frame_governor_note_frame (&g, s.now_us, 5000000, 5000000, 5000000, 34, 34); assert (grd_rdp_frame_governor_choose_qp (&g, s.now_us, 5000000, 5000000, false) == 34);
  assert (grd_rdp_frame_governor_choose_qp (&g, s.now_us, 1, 5000000, true) == 34); int64_t t = grd_rdp_frame_governor_get_sharpen_time (&g); assert (grd_rdp_frame_governor_choose_qp (&g, t, 1, 5000000, false) == 34 && grd_rdp_frame_governor_choose_qp (&g, t, 1, 5000000, true) == 28);
  assert (grd_rdp_frame_governor_choose_qp (&g, t + 20000000, 1, 5000000, true) == 18 && grd_rdp_frame_governor_choose_qp (&g, t + 20000000, 5000000, 5000000, true) == 18);
  { double k = g.complexity; grd_rdp_frame_governor_note_frame (&g, s.now_us, 5000000, 5000000, 20000, 34, 34); assert (g.complexity == k - .5); } puts ("PASS: 很小的首帧不会让下一帧突然变大");
  { GrdRdpFrameGovernor h = { .capacity = 3e6, .constrained_until_us = INT64_MAX, .complexity = 6, .has_complexity = true, .picture_qp = 18 }; const uint32_t T = 5000000; int64_t n = 10000000; int worst = 0;
    /* 切换画面：几帧大变化，画质不低于 V4 的下限；停下 150 ms 后开始补 */
    for (int i = 0; i < 12; i++, n += 40000) { h.complexity = 6; int q = grd_rdp_frame_governor_choose_qp (&h, n, T, T, false); worst = q > worst ? q : worst; grd_rdp_frame_governor_note_frame (&h, n, T, T, 200000, q, q); } assert (worst == GRD_RDP_GOVERNOR_MAX_QP);
    /* 一直在动，超过 0.5 秒才为帧率降低画质；停一下又回到原来的下限 */
    for (int i = 0; i < 5; i++, n += 40000) { h.complexity = 6; int q = grd_rdp_frame_governor_choose_qp (&h, n, T, T, false); worst = q; grd_rdp_frame_governor_note_frame (&h, n, T, T, 200000, q, q); } assert (worst == GRD_RDP_GOVERNOR_MAX_FAST_QP);
    n += 200000; h.complexity = 6; assert (grd_rdp_frame_governor_choose_qp (&h, n, T, T, false) == GRD_RDP_GOVERNOR_MAX_QP); assert (grd_rdp_frame_governor_choose_qp (&h, n, 1, T, true) == 34); puts ("PASS: 切换画面的画质不低于 V4，持续快速变化才让位给帧率"); }
  { GrdRdpFrameGovernor h = { .capacity = 1.4e6, .constrained_until_us = INT64_MAX, .picture_qp = 18 }; const uint32_t T = 5680000, A = 3920000; int64_t n = 10000000; int q;
#define CHOOSE(new) (int) (grd_rdp_frame_governor_choose_qp) (&h, n, A, new ? A : 0, T, false)
#define NOTE(new, kb, q) (grd_rdp_frame_governor_note_frame) (&h, n, A, new ? A : 0, T, (kb) * 1000, q)
    for (int i = 0; i < 40; i++, n += 17000) NOTE (false, 28, 18); assert (CHOOSE (false) <= 20); double moved = h.complexity; /* 实测：滚动中一帧跳过 570 像素，QP18 需要 785 KB */
    assert (CHOOSE (true) == 34); NOTE (true, 311, 34); assert (h.complexity == moved); n += 17000;
    /* 低画质帧之后的滚动要补细节，分几帧补回，每帧不超过目标的 1.5 倍 */
    { int prev = 34, k = 0; double biggest = 0; for (; k < 40 && prev > 19; k++, n += 17000) { q = CHOOSE (false); assert (q <= prev); double kb = 28 * exp2 ((18 - q) / 12.) + 785 * exp2 (1.5) * (exp2 (-q / 12.) - exp2 (-prev / 12.)); biggest = fmax (biggest, kb); NOTE (false, kb, q); printf ("%d/%.0f ", q, kb); prev = q; }
      printf ("低画质帧后滚动：%d 帧回到 QP %d，最大一帧 %.0f KB（一次补齐约 %.0f KB）\n", k, prev, biggest, 28 + 785 * (1 - exp2 (-16 / 12.))); fflush (stdout); assert (prev <= 19 && k <= 25 && biggest < 1.5 * 98); }
    for (int i = 0; i < 10; i++, n += 17000) NOTE (false, 28, 18); q = CHOOSE (true); assert (q == 34);
    for (int i = 0; i < 40; i++, n += 17000) NOTE (true, 311, 34); assert (CHOOSE (true) == 42); /* 视频等持续的新内容仍以帧率为先 */
    n += 200000; assert (CHOOSE (true) == 34); h.constrained_until_us = 0; assert (CHOOSE (true) == 18);
    grd_rdp_frame_governor_reset_picture (&h); h.constrained_until_us = INT64_MAX; h.picture_qp = 18; NOTE (true, 311, 34); q = CHOOSE (false); assert (q >= 26 && q < 34); puts ("PASS: 滚动中突然出现新内容时不沿用滚动的画质，之后的滚动不受影响；持续的新内容仍以帧率为先"); }
  for (int fast = 0; fast < 2; fast++) { GrdRdpFrameWindow w = { .frame_interval_us = fast ? 8333 : 0 }; int64_t n = 1000000; int step = fast ? 8333 : 16667, pending = 0; int64_t due[8];
    /* 网络和解码共 14 毫秒：60 帧时两帧足够，120 帧时需要三帧 */
    for (int i = 0; i < 600; i++, n += step) { while (pending && due[0] <= n) { int64_t at = due[0]; memmove (due, due + 1, sizeof *due * 7); pending--; grd_rdp_frame_window_track (&w, at, pending, 0); } if (pending < (int) (w.size ? w.size : 2)) { due[pending++] = n + 14000; grd_rdp_frame_window_track (&w, n, pending, 20000); } }
    printf ("%d 帧时窗口 %u\n", fast ? 120 : 60, w.size); assert (w.size == (fast ? 3 : 2)); } puts ("PASS: 120 帧时按实际帧间隔放宽在途窗口");
  { GrdRdpFrameGovernor h = { 0 }; GrdRdpLinkSample u = { .now_us = 1000000, .min_rtt_us = 20000, .rtt_us = 20000, .delivery_rate = 2000000, .assumed_rate = 200000 };
#define AT(ms, q, kbps) (u.now_us += (ms) * 1000, u.queued_bytes = (q), u.assumed_rate = (kbps) * 1000, grd_rdp_frame_governor_needs_probe (&h, &u))
#define RUN(q, kbps) for (int i = 0; i < 400; i++) { assert (!AT (3, q, kbps)); grd_rdp_frame_governor_has_room (&h, &u, false); }
    /* 新连接：小数据不触发，第一次大量传输触发一次 */
    for (int i = 0; i < 50; i++) assert (!AT (300, 8000, 200)); assert (AT (16, 60000, 200)); RUN (60000, 2000); assert (h.delivery_capacity == 2000000);
    /* 静止 2 秒以上，记低了才触发，而且只触发一次 */
    assert (!AT (1900, 60000, 200)); for (int i = 0; i < 20; i++) assert (!AT (300, 8000, 200)); assert (AT (16, 60000, 200) && !AT (3, 60000, 200)); RUN (60000, 2000);
    /* 没记低、正在测速、不是 BBR 时都不触发 */
    assert (!AT (5000, 60000, 1100) && !AT (5000, 60000, 0)); u.is_probing = true; assert (!AT (5000, 60000, 200)); u.is_probing = false; assert (AT (5000, 60000, 900));
    GrdRdpFrameGovernor f = { 0 }; u.is_probing = true; assert (!grd_rdp_frame_governor_needs_probe (&f, &u)); puts ("PASS: 静止后或新连接上，记低了网速才重新测速，每次静止最多一次"); }
  double c = g.capacity; grd_rdp_frame_governor_reset_picture (&g); assert (!g.picture_qp && g.capacity == c); puts ("PASS: 分步、小变化沿用画质、恢复、重置"); return 0;
}
