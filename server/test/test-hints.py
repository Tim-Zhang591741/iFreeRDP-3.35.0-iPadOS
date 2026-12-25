"""抽取真实的编码函数，用假 CUDA 和 NVENC 接口核对：每帧提示的位置与数量符合编码器要求，参考的是上一次编码的画面，编码失败时不丢参考；画面记忆存入和取用的编号与编码器保留的画面一致。"""
import subprocess as sp,sys,tempfile
src=open(sys.argv[1]).read();d=sys.argv[2]
def fn(n):
    k=src.index('\n'+n+' (');return src[src.rfind('\n',0,k)+1:src.index('\n}\n',k)+3]
k=src.index('typedef struct _NvEncEncodeSession');struct=src[k:src.index('} NvEncEncodeSession;',k)+22]
hdr=open(d+'/grd-hwaccel-nvidia.h').read();k=hdr.index('typedef enum _GrdNvencCodec');enums=hdr[k:hdr.index('} GrdNvencMotionInfo;')+22]
code=r"""
#include <gio/gio.h>
#include <stdio.h>
#include <string.h>
#include <ffnvcodec/dynlink_loader.h>
#include "grd-rdp-motion.h"
#include "grd-rdp-picture-memory.h"
#define MIN_NEW_CONTENT 20
#define MIN_MEMORY_GAIN 3
#define SUPERBLOCK_SIZE 64
#define HINTS_PER_SUPERBLOCK 4
#define MAX_SUPERBLOCK_MVX 4092
typedef struct _GrdHwAccelNvidia{CudaFunctions*cuda_funcs;NV_ENCODE_API_FUNCTION_LIST nvenc_api;CUfunction cu_bgrx_to_yuv420,cu_bgrx_to_yuv420_10bit;GHashTable*encode_sessions;}GrdHwAccelNvidia;
"""+enums+struct+r"""
static uint32_t grd_get_aligned_size(uint32_t s,uint32_t a){return s+(s%a?a-s%a:0);}
static const char*get_cuda_error_string(GrdHwAccelNvidia*h,CUresult r){return"mock";}static const char*get_last_nvenc_error_string(GrdHwAccelNvidia*h,void*e){return"mock";}
static gboolean grd_hwaccel_nvidia_alloc_mem(GrdHwAccelNvidia*h,CUdeviceptr*p,size_t n){*p=(CUdeviceptr)g_malloc0(n);return TRUE;}
static CUresult CUDAAPI ha(void**p,size_t n,unsigned f){*p=g_malloc0(n);return 0;}
static uint8_t*frame;static int launches,ten;static uint32_t W,H;static gboolean may;static int copies,fail_enc,err_cap,encodes;static int32_t shift;static int hevc;static gboolean want_hints;
static CUresult CUDAAPI launch(CUfunction f,unsigned a,unsigned b,unsigned c,unsigned d,unsigned e,unsigned g,unsigned s,CUstream st,void**args,void**x){launches++;if(f==(CUfunction)2){uint16_t*q=(void*)*(CUdeviceptr*)args[0];for(uint32_t k=0;k<W*H;k++)q[k]=frame[k]<<8;}else memcpy((void*)*(CUdeviceptr*)args[0],frame,W*H);return 0;}
static CUresult CUDAAPI dtoh(void*d,CUdeviceptr s,size_t n,CUstream st){copies++;g_assert(n==W*H);memcpy(d,(void*)s,n);return 0;}static CUresult CUDAAPI sync_(CUstream s){return 0;}
static NVENCSTATUS rr(void*e,NV_ENC_REGISTER_RESOURCE*r){g_assert(r->width==W&&r->height==H&&r->pitch==(W<<ten)&&r->bufferFormat==(ten?NV_ENC_BUFFER_FORMAT_YUV420_10BIT:NV_ENC_BUFFER_FORMAT_NV12));const uint8_t*px=r->resourceToRegister;for(uint32_t k=0;k<W*H;k+=97)g_assert((ten?((const uint16_t*)px)[k]>>8:px[k])==frame[k]);r->registeredResource=e;return 0;}static NVENCSTATUS mp(void*e,NV_ENC_MAP_INPUT_RESOURCE*m){m->mappedResource=e;m->mappedBufferFmt=ten?NV_ENC_BUFFER_FORMAT_YUV420_10BIT:NV_ENC_BUFFER_FORMAT_NV12;return 0;}static NVENCSTATUS un(void*e,void*p){return 0;}
static NVENCSTATUS enc(void*e,NV_ENC_PIC_PARAMS*p){encodes++;g_assert(p->inputPitch==(W<<ten)&&p->bufferFmt==(ten?NV_ENC_BUFFER_FORMAT_YUV420_10BIT:NV_ENC_BUFFER_FORMAT_NV12));if(fail_enc)return 8;
 if(!want_hints){g_assert(!p->meExternalHints&&!p->meExternalSbHints&&!p->meSbHintsCount&&!p->meHintCountsPerBlock[0].numCandsPerSb&&!p->meHintCountsPerBlock[0].numCandsPerBlk16x16);return 0;}
 if(hevc==2){g_assert(p->meExternalSbHints&&!p->meExternalHints&&p->meHintCountsPerBlock[0].numCandsPerSb==4&&!p->meHintCountsPerBlock[0].numCandsPerBlk16x16&&p->meHintRefPicDist[0]==1);uint32_t sc=(W+63)/64,good=0,all=0;g_assert(p->meSbHintsCount==sc*(H/64)*4);
  for(uint32_t i=0;i<p->meSbHintsCount;i++){NVENC_EXTERNAL_ME_SB_HINT*t=&p->meExternalSbHints[i];g_assert(!t->refidx&&!t->direction&&!t->bi&&!t->partition_type&&!t->reserved0&&!t->reserved1&&(t->cu_size&3)==2&&t->last_of_cu==-1&&!!t->last_of_sb==(i%4==3)&&(t->x8&7)==(i&1)*4&&(t->y8&7)==(i>>1&1)*4);
   uint32_t x=i/4%sc*64+(t->x8&7)*8,y=i/4/sc*64+(t->y8&7)*8;if(x+32>W)continue;if(x+32<=W/2/32*32){if((int)(y+32+shift)<=(int)H&&(int)y+shift>=0){all++;good+=t->mvy==shift*4&&!t->mvx;}}else if(x>=(W/2+31)/32*32)g_assert(!t->mvx&&!t->mvy);}
  if(all&&good<all*.95){printf("AV1 提示正确 %u/%u\n",good,all);g_assert_not_reached();}return 0;}
 g_assert(p->meExternalHints&&!p->meExternalSbHints&&p->meHintCountsPerBlock[0].numCandsPerBlk16x16==1&&p->meHintRefPicDist[0]==1);
 uint32_t b=hevc?32:16,cols=(W+b-1)/b,good=0,all=0;for(uint32_t i=0;i<cols*(H/b);i++){NVENC_EXTERNAL_ME_HINT*t=&p->meExternalHints[i];g_assert(!t->refidx&&!t->dir&&!t->partType&&t->lastofPart==-1&&t->lastOfMB==-1);
  uint32_t x=i%cols*b,y=i/cols*b;/* 左半边滚动，右半边不动 */ if(x+b>W)continue;if(x+32<=W/2/32*32){if((int)(y/32*32+32+shift)<=(int)H&&(int)(y/32*32)+shift>=0){all++;good+=t->mvy==shift&&!t->mvx;}}else if(x>=(W/2+31)/32*32)g_assert(!t->mvx&&!t->mvy);}
 if(all&&good<all*.95){printf("提示正确 %u/%u\n",good,all);g_assert_not_reached();}return 0;}
"""+''.join(fn(n) for n in('grd_nvenc_codec_is_av1','get_n_superblocks','prepare_motion_search','set_hint_counts','get_new_blocks','search_memory','find_moved_range','find_moved_area','search_motion','add_superblock_hints','add_motion_hints','convert_frame','grd_hwaccel_nvidia_avc420_prepare_bgrx_frame','use_remembered_picture','remember_picture','update_picture_memory','grd_hwaccel_nvidia_avc420_encode_frame','grd_hwaccel_nvidia_get_motion_info'))+r"""
static unsigned mix(unsigned v){v^=v>>16;v*=0x45d9f3bu;v^=v>>16;v*=0x45d9f3bu;return v^v>>16;}
static void draw(int off){for(uint32_t y=0;y<H;y++)for(uint32_t x=0;x<W;x++)frame[y*W+x]=mix((x/3)*7919u+((y+(x<W/2?off:0))/2)*104729u);}

/* 模拟编码器：按标记存下画面，取用时必须是同一张 */
static uint8_t*ltr[8];static int used,marked;static int64_t clock_us=1000000;
static GrdNvencCodec ltr_codec;static int places=4;static NVENCSTATUS ltr_enc(void*e,NV_ENC_PIC_PARAMS*p){struct{int ltrMarkFrame,ltrMarkFrameIdx,ltrUseFrames;unsigned ltrUseFrameBitmap;}vv,*v=&vv;
#define CP(c) (vv=(typeof(vv)){p->codecPicParams.c.ltrMarkFrame,p->codecPicParams.c.ltrMarkFrameIdx,p->codecPicParams.c.ltrUseFrames,p->codecPicParams.c.ltrUseFrameBitmap})
 if(ltr_codec>=GRD_NVENC_CODEC_AV1)CP(av1PicParams);else CP(hevcPicParams);used=marked=-1;
 g_assert(!(v->ltrMarkFrame&&v->ltrUseFrames));if(v->ltrMarkFrame){marked=v->ltrMarkFrameIdx;g_assert(marked<places);if(!ltr[marked])ltr[marked]=g_malloc(W*H);memcpy(ltr[marked],frame,W*H);}
 if(v->ltrUseFrames){used=__builtin_ctz(v->ltrUseFrameBitmap);g_assert(v->ltrUseFrameBitmap==1u<<used&&ltr[used]);}return 0;}
static void page(int n,int off){for(uint32_t y=0;y<H;y++)for(uint32_t x=0;x<W;x++)frame[y*W+x]=mix((x/3)*7919u+((y+off)/2)*104729u+n*7777777u);}
static void memory_test(GrdHwAccelNvidia*h,GrdNvencCodec codec){ltr_codec=codec;ten=codec==GRD_NVENC_CODEC_AV1_10BIT;printf("note %s\n",ten?"AV1 10 位":codec==GRD_NVENC_CODEC_AV1?"AV1":"HEVC");for(int k=0;k<8;k++)g_clear_pointer(&ltr[k],g_free);NV_ENCODE_API_FUNCTION_LIST*f=&h->nvenc_api;W=2752;H=2112;hevc=TRUE;frame=g_malloc0(W*H);CUdeviceptr nv12=0;int dummy;GrdNvencMotionInfo i;
 NvEncEncodeSession s={.encode_width=W,.encode_height=H,.codec=codec,.encoder=&dummy,.has_memory=TRUE};places=codec>=GRD_NVENC_CODEC_AV1?6:4;grd_rdp_picture_memory_init(&s.memory,places);g_hash_table_insert(h->encode_sessions,GUINT_TO_POINTER(1),&s);g_assert(prepare_motion_search(h,&s,GRD_NVENC_MOTION_HINTS));f->nvEncEncodePicture=ltr_enc;
#define GO(m) may=m;g_assert(grd_hwaccel_nvidia_avc420_prepare_bgrx_frame(h,1,1,&nv12,W,H,W,H,use_memory,0)&&grd_hwaccel_nvidia_avc420_encode_frame(h,1,nv12,may));s.mapped_resource=NULL;s.registered_resource=NULL;s.memory.stored_us-=2000000;grd_hwaccel_nvidia_get_motion_info(h,1,&i);g_assert(i.used_picture==used&&i.stored_picture==marked)
 gboolean use_memory=TRUE;page(1,0);GO(TRUE);g_assert(marked<0&&used<0);/* 关键帧 */GO(FALSE);g_assert(marked<0);GO(TRUE);int one=marked;g_assert(one>=0);GO(TRUE);g_assert(marked<0);
 page(2,0);GO(FALSE);g_assert(used<0&&marked<0);GO(TRUE);int two=marked;g_assert(two>=0&&two!=one);
 page(1,0);GO(TRUE);g_assert(used==one&&!i.stats.changed_blocks&&!memcmp(ltr[used],frame,W*H));GO(TRUE);g_assert(marked<0&&used<0);
 page(2,0);for(int k=0;k<200;k++)frame[(k+300)*W+k]^=255;GO(FALSE);g_assert(used==two&&i.stats.changed_blocks<40);puts("PASS: 切回旧画面时取用正确的一张，画面没变时不重复存入");
 page(1,96);GO(FALSE);g_assert(used==one&&!i.moved_height&&i.stats.main_vector.y==96&&s.motion_vectors[86*30+10].y==96&&(codec>=GRD_NVENC_CODEC_AV1?s.superblock_hints[(15*43+5)*4].mvy==384:s.motion_hints[86*30+10].mvy==96));puts("PASS: 旧画面滚动过也能用，滚动提示指向旧画面");
 GO(TRUE);g_assert(marked==one);/* 同一个窗口的新状态，替换自己 */
 /* 实测过的情形：先前三个页面都取用过，之后换到另外两个页面来回切换，不能互相覆盖 */
#define SHOW(n,o) page(n,o);GO(FALSE);GO(TRUE);seen=used
 int seen;page(3,0);GO(FALSE);GO(TRUE);g_assert(marked>=0&&marked!=one&&marked!=two);SHOW(1,96);page(3,0);GO(FALSE);g_assert(used>=0);
 page(4,0);GO(FALSE);g_assert(used<0);GO(TRUE);int four=marked;page(5,0);GO(FALSE);g_assert(used<0);GO(TRUE);g_assert(marked>=0&&marked!=four);int five=marked;for(int k=0;k<3;k++){page(4,0);GO(FALSE);g_assert(used==four);page(5,0);GO(FALSE);g_assert(used==five);}puts("PASS: 之前用过三个页面后，换到新页面来回切换照样认得");
 for(int n=6;n<4+places;n++){page(n,0);GO(FALSE);g_assert(used<0);GO(TRUE);}for(int k=0;k<2*places;k++){page(4+k%places,0);GO(FALSE);g_assert(used>=0&&!i.stats.changed_blocks);}printf("PASS: %d 个页面轮流切换每次都认得\n",places);
 /* 一直开着的页面不算旧：4 停留很久后，多出来的页面替换的是 5 */
 page(4,0);GO(FALSE);g_assert(used==four);for(int k=0;k<5;k++){GO(TRUE);}page(4+places,0);GO(FALSE);g_assert(used<0);GO(TRUE);g_assert(marked==five);page(4,0);GO(FALSE);g_assert(used==four);puts("PASS: 满了以后丢最久没出现在屏幕上的");
 page(1,96);GO(FALSE);g_assert(used<0);GO(TRUE);
 page(4+places,0);use_memory=FALSE;GO(FALSE);g_assert(used<0);page(1,96);GO(FALSE);g_assert(used<0);use_memory=TRUE;puts("PASS: 开关关闭时不取用");
 gint64 t=g_get_monotonic_time();for(int k=0;k<20;k++){page(30+k,0);}gint64 draw_us=g_get_monotonic_time()-t;t=g_get_monotonic_time();for(int k=0;k<20;k++){page(30+k,0);GO(FALSE);}printf("note 全屏换新画面时每帧检测 %.2f ms\n",(g_get_monotonic_time()-t-draw_us)/20000.);
 grd_rdp_picture_memory_clear(&s.memory);}
int main(void){CudaFunctions cf={.cuMemHostAlloc=ha,.cuLaunchKernel=launch,.cuMemcpyDtoHAsync=dtoh,.cuStreamSynchronize=sync_};GrdHwAccelNvidia h={.cuda_funcs=&cf,.cu_bgrx_to_yuv420=(CUfunction)1,.cu_bgrx_to_yuv420_10bit=(CUfunction)2};NV_ENCODE_API_FUNCTION_LIST*f=&h.nvenc_api;f->nvEncRegisterResource=rr;f->nvEncMapInputResource=mp;f->nvEncUnmapInputResource=(void*)un;f->nvEncUnregisterResource=(void*)un;f->nvEncEncodePicture=enc;h.encode_sessions=g_hash_table_new(NULL,NULL);
 const int size[][2]={{2752,2112},{1936,1088},{1360,768}};
 for(int q=0;q<3;q++)for(int c=0;c<4;c++)for(int m=0;m<3;m++){W=size[q][0];H=size[q][1];hevc=MIN(c,2);ten=c==3;launches=0;want_hints=m==2;frame=g_malloc0(W*H);CUdeviceptr nv12=0;NvEncEncodeSession s={.encode_width=W,.encode_height=H,.codec=c>1?GRD_NVENC_CODEC_AV1+c-2:c?GRD_NVENC_CODEC_HEVC:GRD_NVENC_CODEC_H264};int dummy;s.encoder=&dummy;
  g_hash_table_insert(h.encode_sessions,GUINT_TO_POINTER(1),&s);if(m)g_assert(prepare_motion_search(&h,&s,m));copies=0;GrdNvencMotionInfo i;
#define ENC (grd_hwaccel_nvidia_avc420_prepare_bgrx_frame(&h,1,1,&nv12,W,H,W,H,TRUE,0)&&grd_hwaccel_nvidia_avc420_encode_frame(&h,1,nv12,may))
#define DONE s.mapped_resource=NULL;s.registered_resource=NULL;grd_hwaccel_nvidia_get_motion_info(&h,1,&i)
  int off=0;draw(0);shift=0;g_assert(ENC);DONE;g_assert(!i.stats.changed_blocks&&i.has_hints==(m==2));
  const int v[]={130,-61,31,300,0};for(int k=0;k<5;k++){shift=v[k];off+=v[k]+1000*0;draw(off+5000);if(!k){shift=0;/* 首个大跳变，不要求命中 */want_hints=0;NVENCSTATUS(*keep)(void*,NV_ENC_PIC_PARAMS*)=f->nvEncEncodePicture;f->nvEncEncodePicture=(void*)un;g_assert(ENC);DONE;f->nvEncEncodePicture=keep;want_hints=m==2;continue;}
   if(k==2){/* 编码失败一次后重试，仍以上一次成功编码的画面为参考 */fail_enc=1;g_assert(!ENC);fail_enc=0;s.mapped_resource=NULL;s.registered_resource=NULL;}
   g_assert(ENC);DONE;if(m){if(i.stats.main_vector.y!=v[k])printf("%ux%u k=%d 期望 %d 得到 %d,%d 变化 %u 匹配 %u\n",W,H,k,v[k],i.stats.main_vector.x,i.stats.main_vector.y,i.stats.changed_blocks,i.stats.matched_blocks);g_assert(i.stats.main_vector.y==v[k]&&!i.stats.main_vector.x);if(v[k])g_assert(i.stats.matched_blocks>i.stats.changed_blocks/2&&!i.moved_x&&i.moved_width==W/2/32*32&&i.moved_height>=H-ABS(v[k])-64&&i.moved_y+i.moved_height<=H);else g_assert(!i.moved_height);}}
  g_assert(copies==(m?7:0)&&launches==7<<ten);g_hash_table_remove_all(h.encode_sessions);g_free((void*)nv12);g_free(frame);for(int k=0;k<2;k++)g_free(s.luma[k]);g_free(s.motion_vectors);g_free(s.motion_hints);g_free(s.superblock_hints);}
 puts("PASS: H.264 每 16×16、HEVC 每 32×32、AV1 每 64×64 四条提示（四分之一像素），三种尺寸位置都对；不动的区域为零；关闭时不下载画面");puts("PASS: 编码失败重试后参考仍正确");memory_test(&h,GRD_NVENC_CODEC_HEVC);g_hash_table_remove_all(h.encode_sessions);memory_test(&h,GRD_NVENC_CODEC_AV1);g_hash_table_remove_all(h.encode_sessions);memory_test(&h,GRD_NVENC_CODEC_AV1_10BIT);puts("PASS: 10 位时编码器收到 10 位画面，滚动检测和画面记忆的结果与 8 位相同");return 0;}
"""
with tempfile.TemporaryDirectory() as t:
    sp.run(['gcc','-O1','-I/work/t','-I'+d,'-Wall','-Wno-unused','-fsanitize=undefined','-fsanitize-trap=undefined','-o',t+'/t','-x','c','-',d+'/grd-rdp-motion.c',d+'/grd-rdp-picture-memory.c',*sp.check_output(['pkg-config','--cflags','--libs','gio-2.0','ffnvcodec'],text=True).split()],input=code,text=True,check=True);sys.exit(sp.run([t+'/t']).returncode)
