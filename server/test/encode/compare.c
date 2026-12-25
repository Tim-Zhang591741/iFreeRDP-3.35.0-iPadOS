/* 用真显卡把同一串画面交给编码部分和画质控制，逐帧打印交给编码器的全部内容的校验值：画面、参数、运动提示、QP，
 * 以及编出来的数据。网络用虚拟时间，上一帧的大小会影响下一帧的 QP，所以有一处不同，后面就都会不同。
 * 用法：compare 编码格式(0 H.264，1 HEVC，2 AV1，3 AV1 10 位) 宽 高 网速(字节/秒) */
#include HWACCEL
#include "grd-rdp-frame-governor.h"
#include <math.h>
typedef struct { uint32_t *px; int w, h; } Page;
static uint32_t rnd (uint32_t *s) { *s ^= *s << 13; *s ^= *s >> 17; *s ^= *s << 5; return *s; }
/* 类似网页的长页面：文字行、色块、渐变图片 */
static Page make_page (int w, int h, uint32_t seed)
{
  Page p = { g_malloc ((size_t) w * h * 4), w, h };
  uint32_t bg = seed % 2 ? 0xfffafafa : 0xff202124, fg = seed % 2 ? 0xff202020 : 0xffe8eaed;
  for (int i = 0; i < w * h; i++) p.px[i] = bg;
  for (int y = 20; y + 40 < h; )
    {
      if (rnd (&seed) % 12 == 0)
        {
          int ih = MIN (300, h - y - 1), iw = w / 2, k = rnd (&seed) % 50 + 20;
          for (int j = 0; j < ih; j++) for (int i = 0; i < iw; i++)
            p.px[(y + j) * w + 60 + i] = 0xff000000 | (uint8_t) (128 + 100 * sin (i / (double) k)) << 16 | (uint8_t) (j * 255 / ih) << 8 | (rnd (&seed) & 31);
          y += ih + 20; continue;
        }
      for (int x = 60, end = w - 60 - rnd (&seed) % (w / 2); x + 14 < end; x += rnd (&seed) % 6 ? 14 : 28)
        { uint32_t bits = rnd (&seed); for (int j = 0; j < 22; j++) for (int i = 0; i < 11; i++) if (bits >> ((j / 4 * 4 + i / 3) % 32) & 1) p.px[(y + j) * w + x + i] = fg; }
      y += 34;
    }
  return p;
}
static gboolean any (gpointer k, gpointer v, gpointer d) { return TRUE; }
static uint32_t crc (const uint8_t *d, uint32_t n) { uint32_t h = 2166136261u; while (n--) h = (h ^ *d++) * 16777619u; return h; }
/* 记下经过编码接口的所有参数，指针换成它指向的内容 */
static struct { typeof (((NV_ENCODE_API_FUNCTION_LIST *) 0)->nvEncEncodePicture) encode; typeof (((NV_ENCODE_API_FUNCTION_LIST *) 0)->nvEncInitializeEncoder) init; typeof (((NV_ENCODE_API_FUNCTION_LIST *) 0)->nvEncReconfigureEncoder) reconfigure; } real;
static GrdHwAccelNvidia *hwaccel; static CUdeviceptr view; static uint32_t h_picture, h_params, h_hints, h_init, n_init, n_reconfigure;
#define MIX(h, data, size) (h = h * 31 + crc ((const uint8_t *) (data), size))
static void mix_init (const NV_ENC_INITIALIZE_PARAMS *p) { NV_ENC_INITIALIZE_PARAMS c; memcpy (&c, p, sizeof c); c.encodeConfig = NULL; MIX (h_init, &c, sizeof c); MIX (h_init, p->encodeConfig, sizeof *p->encodeConfig); }
static NVENCSTATUS on_init (void *e, NV_ENC_INITIALIZE_PARAMS *p) { mix_init (p); n_init++; return real.init (e, p); }
static NVENCSTATUS on_reconfigure (void *e, NV_ENC_RECONFIGURE_PARAMS *p) { mix_init (&p->reInitEncodeParams); h_init = h_init * 31 + p->resetEncoder * 2 + p->forceIDR; n_reconfigure++; return real.reconfigure (e, p); }
static NVENCSTATUS on_encode (void *e, NV_ENC_PIC_PARAMS *p)
{
  if (!(p->encodePicFlags & NV_ENC_PIC_FLAG_EOS))
    {
      NV_ENC_PIC_PARAMS c; size_t size = (size_t) p->inputPitch * p->inputHeight * 3 / 2; uint8_t *copy = g_malloc (size); memcpy (&c, p, sizeof c);
      c.inputBuffer = c.outputBitstream = NULL; c.meExternalHints = NULL; c.meExternalSbHints = NULL; h_picture = h_params = h_hints = 0; MIX (h_params, &c, sizeof c);
      if (p->meExternalSbHints) MIX (h_hints, p->meExternalSbHints, p->meSbHintsCount * sizeof *p->meExternalSbHints);
      if (p->meExternalHints) { NvEncEncodeSession *q = g_hash_table_find (hwaccel->encode_sessions, any, NULL); int b = q->codec == GRD_NVENC_CODEC_HEVC ? 32 : 16; MIX (h_hints, p->meExternalHints, (size_t) ((p->inputWidth + b - 1) / b) * (p->inputHeight / b) * sizeof *p->meExternalHints); }
      g_assert (hwaccel->cuda_funcs->cuMemcpyDtoH (copy, view, size) == 0); MIX (h_picture, copy, size); g_free (copy);
    }
  return real.encode (e, p);
}
int main (int argc, char **argv)
{
  int codec = atoi (argv[1]), w = atoi (argv[2]), h = atoi (argv[3]); double rate = atof (argv[4]), wrote = 0, sent = 0, total = 0; uint32_t seed = 99;
  GrdHwAccelNvidia *hw = grd_hwaccel_nvidia_new (NULL); g_assert (hw); hwaccel = hw;
#define HOOK(field, name) real.field = hw->nvenc_api.name; hw->nvenc_api.name = on_##field
  HOOK (encode, nvEncEncodePicture); HOOK (init, nvEncInitializeEncoder); HOOK (reconfigure, nvEncReconfigureEncoder);
  CudaFunctions *cf = hw->cuda_funcs; CUstream stream; CUdeviceptr src; uint32_t id; uint16_t aw, ah;
  GrdRdpFrameGovernor g = {
#ifdef OLD
    .prefer_frame_rate = true
#endif
  };
  GrdRdpFrameWindow win = { .frame_interval_us = 8333 };
  Page page[3] = { make_page (w, h * 4, 11), make_page (w, h * 4, 22), make_page (w, h * 4, 33) }; uint32_t *shot = g_malloc ((size_t) w * h * 4), *old = g_malloc0 ((size_t) w * h * 4);

  g_assert (grd_hwaccel_nvidia_create_cuda_stream (hw, &stream));
  g_assert (grd_hwaccel_nvidia_create_nvenc_session (hw, &id, codec, w, h, &aw, &ah, 120));
  g_assert (cf->cuMemAlloc (&src, (size_t) w * h * 4) == 0);
  setvbuf (stdout, NULL, _IOLBF, 0); printf ("%dx%d\n", aw, ah);
  for (int f = 0; f < 420; f++)
    {
      /* 打字，滚动（速度有快有慢，中间一次大跳），停下补清晰，在两个窗口间来回换，再播一段视频 */
      static int top, cur, y; int64_t now = 1000000 + (int64_t) f * 16667; uint32_t changed = 0, fresh = 0, qp = 0, size, avg, tot = w * h; uint8_t *bits; GrdNvencMotionInfo m = { 0 };
      top = f < 40 ? 0 : f < 160 ? top + (int) (30 + 28 * sin (f / 9.)) + (f == 100 ? 700 : 0) : top; if (f >= 210 && f < 300) cur = (f / 15) % 3; if (f >= 300 && f < 340) top = MAX (0, top - 90); top = MIN (top, h * 3 - 1);
      for (int j = 0; j < h; j++) memcpy (shot + (size_t) j * w, page[cur].px + (size_t) (top + j) * w, w * 4);
      if (f < 40) for (int k = 0; k <= f; k++) for (int j = 0; j < 20; j++) for (int i = 0; i < 9; i++) shot[(200 + j) * w + 80 + k * 12 + i] = (k * 7 + i * j) & 2 ? 0xff0000ff : 0xffffffff;
      if (f >= 340 && f < 400) for (int j = 0; j < 600; j++) for (int i = 0; i < 800; i++) shot[(100 + j) * w + 300 + i] = 0xff000000 | ((i + f * 5) & 255) << 16 | ((j + f * 3) & 255) << 8 | (rnd (&seed) & 63);
      for (int j = 0; j < h; j += 64) for (int i = 0; i < w; i += 64) { int d = 0; for (int b = 0; b < 64 && j + b < h && !d; b++) d = memcmp (shot + (size_t) (j + b) * w + i, old + (size_t) (j + b) * w + i, MIN (64, w - i) * 4) != 0; changed += d ? 4096 : 0; } changed = MIN (changed, tot);
      sent = MIN (wrote, sent + rate / 60); 
      GrdRdpLinkSample s = { .now_us = now, .min_rtt_us = 20000, .rtt_us = 20000 + (wrote - sent) / rate * 1e6, .delivery_rate = rate * (wrote > sent ? 1 : .3), .app_limited = wrote <= sent, .transfer_rate = win.transfer_rate, .queued_bytes = wrote - sent, .unsent_bytes = MAX (0, wrote - sent - 150000), .assumed_rate = rate };
      int probe = grd_rdp_frame_governor_needs_probe (&g, &s), room = grd_rdp_frame_governor_has_room (&g, &s, false), drained = grd_rdp_frame_governor_is_drained (&s);
      grd_rdp_frame_window_track (&win, now, (uint32_t) ceil ((wrote - sent) / rate * 30), 0);
      gboolean sharpen = !changed && drained && grd_rdp_frame_governor_is_coarse (&g) && now >= grd_rdp_frame_governor_get_sharpen_time (&g);
      if (!room || (!changed && !sharpen)) { printf ("%d - room=%d probe=%d window=%u\n", f, room, probe, win.size); continue; }
      if (f == 380) printf ("switch %d\n", grd_hwaccel_nvidia_set_codec (hw, id, codec == 0 ? 0 : codec - 1, GRD_NVENC_MOTION_HINTS));
      else if (!f) printf ("hints %d\n", grd_hwaccel_nvidia_set_codec (hw, id, codec, GRD_NVENC_MOTION_HINTS));
      if (f == 390) printf ("restart %d\n", grd_hwaccel_nvidia_restart_nvenc_session (hw, id));
      memcpy (old, shot, (size_t) w * h * 4);
      /* 不带队列的上传会在到达显存之前返回 */
      g_assert (cf->cuMemcpyHtoDAsync (src, shot, (size_t) w * h * 4, stream) == 0 && cf->cuStreamSynchronize (stream) == 0);
      gboolean large = grd_rdp_frame_governor_is_large (changed, tot);
#ifdef OLD
      g_assert (grd_hwaccel_nvidia_avc420_prepare_bgrx_frame (hw, id, src, &view, 0, 0, w, h, aw, ah, large, stream));
#else
      g_assert (grd_hwaccel_nvidia_avc420_prepare_bgrx_frame (hw, id, src, &view, w, h, aw, ah, large, stream));
#endif
      grd_hwaccel_nvidia_get_motion_info (hw, id, &m); if (m.has_hints) fresh = (m.stats.changed_blocks - m.stats.matched_blocks) * GRD_RDP_MOTION_BLOCK_SIZE * GRD_RDP_MOTION_BLOCK_SIZE;
      qp = grd_rdp_frame_governor_choose_qp (&g, now, changed, fresh, tot, drained); g_assert (qp && grd_hwaccel_nvidia_set_constant_qp (hw, id, qp));
      g_assert (grd_hwaccel_nvidia_avc420_encode_frame (hw, id, view, qp <= GRD_RDP_GOVERNOR_BASE_QP && (sharpen || !large)));
      grd_hwaccel_nvidia_get_motion_info (hw, id, &m);
      g_assert (grd_hwaccel_nvidia_avc420_retrieve_bitstream (hw, id, &bits, &size, &avg));
      total += size;
      grd_rdp_frame_governor_note_frame (&g, now, changed, fresh, tot, size, qp);
      printf ("%d qp=%u/%u size=%u data=%08x picture=%08x params=%08x hints=%08x config=%08x/%u/%u changed=%u new=%u move=%d,%d area=%u,%u,%u,%u used=%d stored=%d room=%d probe=%d window=%u limit=%u\n", f, qp, avg, size, crc (bits, size), h_picture, h_params, h_hints, h_init, n_init, n_reconfigure, changed, fresh, m.stats.main_vector.x, m.stats.main_vector.y,
              m.moved_x, m.moved_y, m.moved_width, m.moved_height, m.used_picture, m.stored_picture, room, probe, win.size, g.queue_limit);
      wrote += size; g_free (bits);
    }
  grd_hwaccel_nvidia_free_nvenc_session (hw, id); fprintf (stderr, "total=%.0f\n", total); puts ("done"); fflush (stdout); _exit (0);
}
