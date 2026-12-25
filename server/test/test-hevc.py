"""抽取真实的画面管线函数：核对 HEVC 能力协商、编码格式选择，并用 FreeRDP 3.35 客户端的真实解析代码读回 HEVC420 数据。"""
import re,subprocess as sp,sys,tempfile
pipe,client=(open(p).read() for p in sys.argv[1:3])
def fn(s,n):
    k=s.index(n if n.startswith('static') else '\n'+n+' (');a=s.rfind('\n\n',0,k+1)+2
    return s[a:s.index('\n}\n',k)+3]
def cfn(n):
    k=client.index('static UINT '+n+'(');return client[k:client.index('\n}\n',k)+3]
code=r'''
#include <gio/gio.h>
#include <stdio.h>
#include <string.h>
#include <freerdp/channels/rdpgfx.h>
#include <freerdp/freerdp.h>
#include <winpr/stream.h>
#define CAPVERSION_112 0x000B0200
#define CAPS_FLAG_HEVC_ENABLE 0x00000400
#define CAPS_FLAG_AV1_10BIT_SUPPORTED 0x40000000
typedef enum{GRD_NVENC_CODEC_H264,GRD_NVENC_CODEC_HEVC,GRD_NVENC_CODEC_AV1,GRD_NVENC_CODEC_AV1_10BIT}GrdNvencCodec;
typedef enum{GRD_NVENC_MOTION_OFF,GRD_NVENC_MOTION_WATCH,GRD_NVENC_MOTION_HINTS}GrdNvencMotion;
typedef struct{int hwaccel_nvidia;}GrdRdpDvcGraphicsPipeline;
typedef struct{uint32_t encode_session_id;gboolean can_use_av1_10bit,can_use_av1,can_use_hevc;GrdNvencCodec requested_codec,codec;GrdNvencMotion requested_motion;gboolean has_first_frame;}HWAccelContext;
typedef struct{struct{gboolean motion_hints_failed;struct{gboolean avoid_hints;}motion_guard;}flow;}GrdRdpSurface;
static int set_ok=1,sets;
static GrdNvencMotion mo;static gboolean grd_hwaccel_nvidia_set_codec(int h,uint32_t id,GrdNvencCodec c,GrdNvencMotion m){sets++;mo=m;return set_ok;}
'''
k=pipe.index('static uint32_t cap_list[]');code+=pipe[k:pipe.index('};',k)+3]
code+='static gboolean wants_10bit(gboolean av1,uint32_t flags){struct{gboolean client_supports_av1,client_supports_av1_10bit;}q={av1},*graphics_pipeline=&q;'+re.search(r'(?s)graphics_pipeline->client_supports_av1_10bit =.*?;',pipe)[0]+'return q.client_supports_av1_10bit;}\n'
for n in('is_usable_cap_set','cap_sets_contains_supported_version','cap_sets_would_disable_avc','update_codec','give_up_codec','write_hevc420_bitmap_stream'):code+=fn(pipe,n)
code+=r'''
/* 客户端 3.35 */
#ifndef WINPR_C_ARRAY_INIT
#define WINPR_C_ARRAY_INIT {0}
#endif
#define RDPGFX_CAPVERSION_113 0x000b0300
#define RDPGFX_CAPVERSION_115 0x000b0500
typedef struct{struct{wLog*log;}base;RDPGFX_CAPSET ConnectionCaps;}RDPGFX_PLUGIN;
#define RDPGFX_MAX_META_REGION_COUNT 139264
#define free_h264_metablock free_meta
static RDPGFX_AVC420_BITMAP_STREAM want;static int got;
static void free_h264_metablock(RDPGFX_H264_METABLOCK*m){free(m->regionRects);free(m->quantQualityVals);}
static UINT rdpgfx_read_rect16(wStream*s,RECTANGLE_16*r){Stream_Read_UINT16(s,r->left);Stream_Read_UINT16(s,r->top);Stream_Read_UINT16(s,r->right);Stream_Read_UINT16(s,r->bottom);return 0;}
static UINT logSurfaceCommand(RDPGFX_PLUGIN*g,RDPGFX_SURFACE_COMMAND*c){const RDPGFX_HEVC_BITMAP_STREAM*h=c->extra;g_assert_cmpuint(h->meta.numRegionRects,==,want.meta.numRegionRects);
 g_assert(!memcmp(h->meta.regionRects,want.meta.regionRects,8*h->meta.numRegionRects));for(UINT32 i=0;i<h->meta.numRegionRects;i++)g_assert(h->meta.quantQualityVals[i].qp==22&&h->meta.quantQualityVals[i].p==(i&1)&&h->meta.quantQualityVals[i].qualityVal==100);
 g_assert(h->length==want.length&&!memcmp(h->data,want.data,h->length)&&h->frameAttributes==-1);got++;return 0;}
'''
s=cfn('rdpgfx_read_h264_metablock')
code+=s.replace("(gfx->base.log, s, regionRect, FALSE)","(s, regionRect)")+cfn('rdpgfx_decode_HEVC')
code+=r'''
int main(void){
 RDPGFX_CAPSET c[3]={{RDPGFX_CAPVERSION_107,4,0},{CAPVERSION_112,4,CAPS_FLAG_HEVC_ENABLE},{RDPGFX_CAPVERSION_106,4,0}};
#define PICK(c,n) ({uint32_t v=0;for(guint i=0;i<G_N_ELEMENTS(cap_list)&&!v;i++)for(int j=0;j<(n);j++)if(is_usable_cap_set(&(c)[j],cap_list[i])){v=cap_list[i];break;}v;})
 g_assert(PICK(c,3)==CAPVERSION_112&&!cap_sets_would_disable_avc(c,3));
 c[1].flags=0;g_assert(PICK(c,3)==RDPGFX_CAPVERSION_107);g_assert(!cap_sets_contains_supported_version(&c[1],1));
 c[1].flags=CAPS_FLAG_HEVC_ENABLE|RDPGFX_CAPS_FLAG_AVC_DISABLED;g_assert(PICK(c,3)==RDPGFX_CAPVERSION_107&&!cap_sets_would_disable_avc(c,3));
 puts("PASS: 只有客户端声明 HEVC 且保留 H.264 时才选 11.2，否则照旧选 10.7；只带无用 11.2 的客户端会被正常拒绝");
 {RDPGFX_CAPSET a[4]={{RDPGFX_CAPVERSION_107,4,0},{CAPVERSION_112,4,CAPS_FLAG_HEVC_ENABLE},{RDPGFX_CAPVERSION_FRDP_1,4,CAPS_FLAG_HEVC_ENABLE|RDPGFX_CAPS_FLAG_AV1_I444_DISABLED},{RDPGFX_CAPVERSION_106,4,0}};
 g_assert(PICK(a,4)==RDPGFX_CAPVERSION_FRDP_1&&!cap_sets_would_disable_avc(a,4));a[2].flags=RDPGFX_CAPS_FLAG_AV1_I444_DISABLED;g_assert(PICK(a,4)==CAPVERSION_112);
 a[2].flags=CAPS_FLAG_HEVC_ENABLE|RDPGFX_CAPS_FLAG_AVC_DISABLED;g_assert(PICK(a,4)==CAPVERSION_112);puts("PASS: 只有客户端声明能在 AV1 下继续收 HEVC 和 H.264 时才选 AV1；旧版应用照旧选 HEVC");
 c[1].flags=CAPS_FLAG_HEVC_ENABLE;g_assert(PICK(c,3)==CAPVERSION_112);}
 GrdRdpDvcGraphicsPipeline p={0};HWAccelContext h={.can_use_hevc=1,.requested_codec=GRD_NVENC_CODEC_HEVC,.codec=GRD_NVENC_CODEC_HEVC,.has_first_frame=1};GrdRdpSurface s={.flow.motion_hints_failed=1};
 update_codec(&p,&h,&s);g_assert(!sets&&h.has_first_frame);h.can_use_hevc=0;update_codec(&p,&h,&s);update_codec(&p,&h,&s);g_assert(sets==1&&h.codec==GRD_NVENC_CODEC_H264&&!h.has_first_frame);
 h.has_first_frame=1;h.can_use_hevc=1;set_ok=0;update_codec(&p,&h,&s);update_codec(&p,&h,&s);g_assert(sets==2&&h.codec==GRD_NVENC_CODEC_H264&&h.has_first_frame);
 h=(HWAccelContext){.can_use_hevc=0,.requested_codec=GRD_NVENC_CODEC_HEVC,.codec=GRD_NVENC_CODEC_HEVC};set_ok=1;update_codec(&p,&h,&s);g_assert(h.codec==GRD_NVENC_CODEC_H264);
 h=(HWAccelContext){.codec=GRD_NVENC_CODEC_H264};sets=0;update_codec(&p,&h,&s);g_assert(!sets);puts("PASS: 切换失败不反复重试；HEVC 编码出错后改用 H.264；普通客户端不受影响");
 h=(HWAccelContext){.can_use_hevc=1,.requested_codec=GRD_NVENC_CODEC_HEVC,.codec=GRD_NVENC_CODEC_HEVC};sets=0;s.flow.motion_hints_failed=0;update_codec(&p,&h,&s);update_codec(&p,&h,&s);g_assert(sets==1&&mo==GRD_NVENC_MOTION_HINTS);
 s.flow.motion_guard.avoid_hints=1;h.has_first_frame=1;update_codec(&p,&h,&s);g_assert(sets==2&&mo==GRD_NVENC_MOTION_WATCH&&!h.has_first_frame);s.flow.motion_hints_failed=1;update_codec(&p,&h,&s);update_codec(&p,&h,&s);g_assert(sets==3&&mo==GRD_NVENC_MOTION_OFF);puts("PASS: 运动提示、只检测、关闭三种状态切换正确，不反复重建");
 {GrdRdpSurface z={.flow.motion_hints_failed=1};h=(HWAccelContext){.can_use_av1=1,.can_use_hevc=1,.requested_codec=GRD_NVENC_CODEC_AV1,.codec=GRD_NVENC_CODEC_AV1,.has_first_frame=1};sets=0;update_codec(&p,&h,&z);g_assert(!sets);
 give_up_codec(&h);update_codec(&p,&h,&z);g_assert(h.codec==GRD_NVENC_CODEC_HEVC&&!h.has_first_frame);give_up_codec(&h);update_codec(&p,&h,&z);g_assert(h.codec==GRD_NVENC_CODEC_H264&&sets==2);puts("PASS: AV1 出错退到 HEVC，再出错退到 H.264");}
 {GrdRdpSurface z={.flow.motion_hints_failed=1};h=(HWAccelContext){.can_use_av1_10bit=1,.can_use_av1=1,.can_use_hevc=1,.requested_codec=GRD_NVENC_CODEC_AV1_10BIT,.codec=GRD_NVENC_CODEC_AV1_10BIT,.has_first_frame=1};sets=0;update_codec(&p,&h,&z);g_assert(!sets);
 static const GrdNvencCodec next[]={GRD_NVENC_CODEC_AV1,GRD_NVENC_CODEC_HEVC,GRD_NVENC_CODEC_H264};for(int k=0;k<3;k++){give_up_codec(&h);update_codec(&p,&h,&z);g_assert(h.codec==next[k]);}puts("PASS: 10 位出错依次退到 8 位、HEVC、H.264");}
 {const uint32_t t=CAPS_FLAG_AV1_10BIT_SUPPORTED;g_assert(wants_10bit(1,t|1)&&!wants_10bit(1,~t)&&!wants_10bit(0,t));puts("PASS: 只有客户端声明能解 10 位时才用");}
 {RDPGFX_CAPSET a[1]={{RDPGFX_CAPVERSION_FRDP_1,4,CAPS_FLAG_HEVC_ENABLE|CAPS_FLAG_AV1_10BIT_SUPPORTED}};g_assert(PICK(a,1)==RDPGFX_CAPVERSION_FRDP_1);}
 RDPGFX_PLUGIN g={.base.log=WLog_Get("t"),.ConnectionCaps.version=CAPVERSION_112};wStream*st=Stream_New(NULL,16);
 for(int n=1;n<=300;n+=n<4?1:37)for(int len=1;len<=400000;len=len*9+5){RECTANGLE_16*r=g_new0(RECTANGLE_16,n);RDPGFX_H264_QUANT_QUALITY*q=g_new0(RDPGFX_H264_QUANT_QUALITY,n);BYTE*d=g_malloc(len);for(int i=0;i<len;i++)d[i]=g_random_int();
  for(int i=0;i<n;i++){r[i]=(RECTANGLE_16){i,i*3,2752-i,2064-i};q[i].qp=22;q[i].p=i&1;q[i].qualityVal=100;}
  want=(RDPGFX_AVC420_BITMAP_STREAM){.meta={n,r,q},.length=len,.data=d};write_hevc420_bitmap_stream(st,&want);
  RDPGFX_SURFACE_COMMAND cmd={.data=Stream_Buffer(st),.length=Stream_GetPosition(st)};int b=got;g_assert(rdpgfx_decode_HEVC(&g,&cmd)==CHANNEL_RC_OK&&got==b+1);g_free(r);g_free(q);g_free(d);}
 Stream_Free(st,TRUE);printf("PASS: %d 组 HEVC420 数据由 FreeRDP 3.35 客户端代码完整读回\n",got);return 0;}
'''
with tempfile.TemporaryDirectory() as t:
    sp.run(['gcc','-DWITH_GFX_AV1','-std=gnu23','-Wall','-Wno-unused','-fsanitize=undefined','-fsanitize-trap=undefined','-o',t+'/t','-x','c','-',*sp.check_output(['pkg-config','--cflags','--libs','gio-2.0','freerdp3','winpr3'],text=True).split()],input=code,text=True,check=True);sys.exit(sp.run([t+'/t']).returncode)
