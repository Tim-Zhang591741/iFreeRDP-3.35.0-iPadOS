/* 最小程序：只调用显卡接口。建编码器 A，(建 B)，销毁 A，等 3 秒。用法：min 顺序(0 只建 A 再销毁；1 先建 B 再销毁 A；2 先销毁 A 再建 B；3 只建 A 不销毁) 预热(1 先申请并释放一大块内存) 编码帧(0/1) */
#include <ffnvcodec/dynlink_loader.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static NV_ENCODE_API_FUNCTION_LIST api = { NV_ENCODE_API_FUNCTION_LIST_VER }; static CUcontext ctx;
#define OK(x) do { int r = (x); if (r) { printf ("line %d: %d\n", __LINE__, r); fflush (stdout); _exit (3); } } while (0)
static void *make (void)
{
  void *e; NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS o = { NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS_VER, NV_ENC_DEVICE_TYPE_CUDA, ctx, 0, NVENCAPI_VERSION };
  NV_ENC_PRESET_CONFIG c = { NV_ENC_PRESET_CONFIG_VER, .presetCfg = { NV_ENC_CONFIG_VER } };
  OK (api.nvEncOpenEncodeSessionEx (&o, &e)); OK (api.nvEncGetEncodePresetConfigEx (e, NV_ENC_CODEC_HEVC_GUID, NV_ENC_PRESET_P4_GUID, NV_ENC_TUNING_INFO_ULTRA_LOW_LATENCY, &c));
  NV_ENC_INITIALIZE_PARAMS i = { NV_ENC_INITIALIZE_PARAMS_VER, NV_ENC_CODEC_HEVC_GUID, NV_ENC_PRESET_P4_GUID, 1920, 1088, 1920, 1088, 60, 1, .enablePTD = 1, .encodeConfig = &c.presetCfg, .tuningInfo = NV_ENC_TUNING_INFO_ULTRA_LOW_LATENCY };
  OK (api.nvEncInitializeEncoder (e, &i)); return e;
}
static void drop (void *e) { NV_ENC_PIC_PARAMS p = { NV_ENC_PIC_PARAMS_VER, .encodePicFlags = NV_ENC_PIC_FLAG_EOS }; printf ("EOS %d\n", api.nvEncEncodePicture (e, &p)); OK (api.nvEncDestroyEncoder (e)); }
#include <pthread.h>
static int run (int argc, char **argv)
{
  int mode = atoi (argv[1]); CudaFunctions *cf = NULL; NvencFunctions *nf = NULL; void *a, *b = NULL;
  if (atoi (argv[2])) { void *p = malloc (30 << 20); memset (p, 1, 30 << 20); free (p); }
  OK (cuda_load_functions (&cf, NULL)); OK (nvenc_load_functions (&nf, NULL)); OK (cf->cuInit (0)); OK (cf->cuCtxCreate (&ctx, 0, 0)); OK (nf->NvEncodeAPICreateInstance (&api));
  a = make (); if (mode == 1) b = make (); if (mode != 3) drop (a); if (mode == 2) b = make ();
  usleep (3000000); (void) b; puts ("alive"); fflush (stdout); _exit (0);
}
static char **av; static void *th (void *x) { run (3, av); return 0; }
int main (int argc, char **argv) { pthread_t t; av = argv; if (argc > 3) { pthread_create (&t, 0, th, 0); pthread_join (t, 0); } return run (argc, argv); }
