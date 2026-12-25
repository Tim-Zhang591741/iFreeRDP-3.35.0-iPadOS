/* 在真显卡上换编码器，每步后等驱动的后台线程跑一轮。用法：replace 场景(0 换编码器；1 新会话建好后旧会话才结束；2 新编码器建不起来) */
#include HWACCEL
#include <math.h>
static CUstream stream; static CUdeviceptr src;
static NVENCSTATUS (*real_init) (void *, NV_ENC_INITIALIZE_PARAMS *); static int fail;
static NVENCSTATUS on_init (void *e, NV_ENC_INITIALIZE_PARAMS *p) { return fail ? NV_ENC_ERR_OUT_OF_MEMORY : real_init (e, p); }
static uint32_t make (GrdHwAccelNvidia *hw) { uint32_t id; uint16_t w, h; g_assert (grd_hwaccel_nvidia_create_nvenc_session (hw, &id, GRD_NVENC_CODEC_AV1_10BIT, 2752, 2064, &w, &h, 60)); return id; }
static gboolean encode (GrdHwAccelNvidia *hw, uint32_t id, CUdeviceptr *view)
{
  uint8_t *bits; uint32_t size, qp; GrdNvencMotionInfo m;
#ifdef OLD
  gboolean ok = grd_hwaccel_nvidia_avc420_prepare_bgrx_frame (hw, id, src, view, 0, 0, 2752, 2064, 2752, 2112, FALSE, stream);
#else
  gboolean ok = grd_hwaccel_nvidia_avc420_prepare_bgrx_frame (hw, id, src, view, 2752, 2064, 2752, 2112, FALSE, stream);
#endif
  grd_hwaccel_nvidia_get_motion_info (hw, id, &m); ok = grd_hwaccel_nvidia_set_constant_qp (hw, id, 22) && ok;
  if (!ok || !grd_hwaccel_nvidia_avc420_encode_frame (hw, id, *view, FALSE)) return FALSE;
  g_assert (grd_hwaccel_nvidia_avc420_retrieve_bitstream (hw, id, &bits, &size, &qp) && size); g_free (bits); return TRUE;
}
#define SETTLE() do { for (int k = 0; k < 25; k++) { g_usleep (100000); } } while (0)
int main (int argc, char **argv)
{
  int mode = atoi (argv[1]); GrdHwAccelNvidia *hw = grd_hwaccel_nvidia_new (NULL); CUdeviceptr v1 = 0, v2 = 0; uint32_t a, b; g_assert (hw);
  g_assert (grd_hwaccel_nvidia_create_cuda_stream (hw, &stream) && hw->cuda_funcs->cuMemAlloc (&src, 2752 * 2064 * 4) == 0);
  real_init = hw->nvenc_api.nvEncInitializeEncoder; hw->nvenc_api.nvEncInitializeEncoder = on_init;
  a = make (hw); g_assert (grd_hwaccel_nvidia_set_codec (hw, a, GRD_NVENC_CODEC_AV1_10BIT, GRD_NVENC_MOTION_HINTS) && encode (hw, a, &v1)); SETTLE (); g_assert (encode (hw, a, &v1));
  if (mode == 0) for (int i = 0; i < 4; i++) { gint64 t = g_get_monotonic_time (); g_assert (grd_hwaccel_nvidia_restart_nvenc_session (hw, a)); printf ("换编码器 %.0f 毫秒\n", (g_get_monotonic_time () - t) / 1000.); g_assert (encode (hw, a, &v1)); SETTLE (); g_assert (encode (hw, a, &v1)); }
  if (mode == 1) for (int i = 0; i < 4; i++) { b = make (hw); g_assert (encode (hw, b, &v2) && encode (hw, a, &v1)); grd_hwaccel_nvidia_free_nvenc_session (hw, a); SETTLE (); g_assert (encode (hw, b, &v2)); a = b; if (i == 2) g_assert (grd_hwaccel_nvidia_set_codec (hw, a, GRD_NVENC_CODEC_AV1_10BIT, GRD_NVENC_MOTION_HINTS)); SETTLE (); g_assert (encode (hw, a, &v1)); }
  if (mode == 2) { fail = 1; g_assert (!grd_hwaccel_nvidia_restart_nvenc_session (hw, a) && !encode (hw, a, &v1)); SETTLE (); grd_hwaccel_nvidia_free_nvenc_session (hw, a); fail = 0; a = make (hw); g_assert (encode (hw, a, &v1)); SETTLE (); }
  grd_hwaccel_nvidia_free_nvenc_session (hw, a); SETTLE (); g_assert (g_hash_table_size (hw->encode_sessions) == 0); puts ("done"); fflush (stdout); _exit (0);
}
