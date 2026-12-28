"""抽取真实的会话创建函数，用假 NVENC 接口核对：低延迟预设的参数正确；预设或初始化失败时自动退回，参数与上游逐字节相同。"""
import re,subprocess as sp,sys,tempfile
def fn(s,n):
    k=s.index('\n'+n+' ('); return s[s.rfind('\n',0,k)+1:s.index('\n}\n',k)+3]
new,old=open(sys.argv[1]).read(),open(sys.argv[2]).read()
code=r'''
#include <gio/gio.h>
#include <stdio.h>
#include <string.h>
#include <ffnvcodec/nvEncodeAPI.h>
typedef enum{GRD_NVENC_CODEC_H264,GRD_NVENC_CODEC_HEVC,GRD_NVENC_CODEC_AV1,GRD_NVENC_CODEC_AV1_10BIT}GrdNvencCodec;gboolean grd_nvenc_codec_is_av1(GrdNvencCodec);
#define SUPERBLOCK_SIZE 64
#define HINTS_PER_SUPERBLOCK 4
#define MIN_REMEMBERED_PICTURES 4
#include <ffnvcodec/dynlink_loader.h>
#include "motion-cpu.h"
typedef enum{GRD_NVENC_MOTION_OFF,GRD_NVENC_MOTION_WATCH,GRD_NVENC_MOTION_HINTS}GrdNvencMotion;
typedef struct{NV_ENCODE_API_FUNCTION_LIST nvenc_api;CudaFunctions*cuda_funcs;void*cu_context;GHashTable*encode_sessions;GList*retired_sessions;uint64_t next_encoder_serial;CUfunction cu_bgrx_to_yuv420_10bit;CUmodule cu_module_motion_utils;GrdRdpMotionCudaKernels motion_kernels;}GrdHwAccelNvidia;
typedef struct{GrdHwAccelNvidia*hw;void*encoder;uint64_t serial;NV_ENC_OUTPUT_PTR buffer_out;uint16_t surface_width,surface_height,refresh_rate;GrdNvencCodec codec;uint32_t requested_preset,constant_qp,encode_width,encode_height;GrdNvencMotion requested_motion,motion;GrdRdpMotionVector*motion_vectors;NVENC_EXTERNAL_ME_HINT*motion_hints;NVENC_EXTERNAL_ME_SB_HINT*superblock_hints;GrdRdpMotionCuda*motion_cuda;gboolean has_memory;GrdRdpPictureMemory memory;GrdRdpMotionVector*memory_vectors;NV_ENC_INITIALIZE_PARAMS init_params;NV_ENC_CONFIG encode_config;}NvEncEncodeSession;
static int opened,closed,fail_preset,fail_init_preset,fail_all,enc_obj; static NV_ENC_INITIALIZE_PARAMS ip; static NV_ENC_CONFIG cfg;
static int max_ltr=7,fail_ltr;static NVENCSTATUS caps(void*e,GUID g,NV_ENC_CAPS_PARAM*p,int*v){g_assert(p->capsToQuery==NV_ENC_CAPS_NUM_MAX_LTR_FRAMES);*v=max_ltr;return 0;}static int fail_hints;static const char*get_cuda_error_string(GrdHwAccelNvidia*h,CUresult r){return"mock";}
static GString*order;static void nvenc_encode_session_free(NvEncEncodeSession*s){if(s->encoder)closed++;if(order)g_string_append_printf(order,"-%d",(int)s->serial);if(s->motion_cuda)grd_rdp_motion_cuda_free(s->motion_cuda);g_free(s->motion_vectors);g_free(s->motion_hints);g_free(s->superblock_hints);g_free(s->memory_vectors);g_free(s);}
G_DEFINE_AUTOPTR_CLEANUP_FUNC(NvEncEncodeSession,nvenc_encode_session_free)
static NvEncEncodeSession*nvenc_encode_session_new(GrdHwAccelNvidia*h,uint32_t w,uint32_t x){NvEncEncodeSession*s=g_new0(NvEncEncodeSession,1);s->hw=h;s->serial=h->next_encoder_serial++;if(order)g_string_append_printf(order,"+%d",(int)s->serial);s->encode_width=w;s->encode_height=x;return s;}
static uint32_t get_next_free_encode_session_id(GrdHwAccelNvidia*h){uint32_t i=1;while(g_hash_table_contains(h->encode_sessions,GUINT_TO_POINTER(i)))i++;return i;}
static uint32_t grd_get_aligned_size(uint32_t s,uint32_t a){return s+(s%a?a-s%a:0);}
static const char*get_last_nvenc_error_string(GrdHwAccelNvidia*h,void*e){return"mock";}
static NVENCSTATUS op(NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS*p,void**e){*e=&enc_obj;opened++;return 0;}
static int fail_hevc,fail_av1;static GUID pguid;static NVENCSTATUS pc(void*e,GUID g,GUID p,NV_ENC_TUNING_INFO t,NV_ENC_PRESET_CONFIG*c){pguid=g;if(fail_preset||(fail_av1&&!memcmp(&g,&NV_ENC_CODEC_AV1_GUID,16)))return 8;if(!memcmp(&g,&NV_ENC_CODEC_HEVC_GUID,16)){if(fail_hevc)return 8;c->presetCfg.gopLength=30;c->presetCfg.encodeCodecConfig.hevcConfig.idrPeriod=30;c->presetCfg.encodeCodecConfig.hevcConfig.maxNumRefFramesInDPB=5;return 0;}c->presetCfg.rcParams.enableAQ=1;c->presetCfg.rcParams.multiPass=2;c->presetCfg.rcParams.averageBitRate=5000000;c->presetCfg.rcParams.vbvBufferSize=99;c->presetCfg.gopLength=30;c->presetCfg.encodeCodecConfig.h264Config.maxNumRefFrames=3;c->presetCfg.encodeCodecConfig.h264Config.idrPeriod=30;return 0;}
static NVENCSTATUS in(void*e,NV_ENC_INITIALIZE_PARAMS*p){if((fail_ltr&&!memcmp(&p->encodeGUID,&NV_ENC_CODEC_HEVC_GUID,16)&&p->encodeConfig->encodeCodecConfig.hevcConfig.enableLTR)||(fail_hints&&p->enableExternalMEHints)||fail_all||(fail_hevc&&!memcmp(&p->encodeGUID,&NV_ENC_CODEC_HEVC_GUID,16))||(fail_init_preset&&p->tuningInfo))return 8;ip=*p;cfg=*p->encodeConfig;ip.encodeConfig=NULL;return 0;}
static NV_ENC_RECONFIGURE_PARAMS rp;static NV_ENC_CONFIG rcfg;static int nrec,fail_rec;static NVENCSTATUS rec(void*e,NV_ENC_RECONFIGURE_PARAMS*p){nrec++;if(fail_rec)return 8;rp=*p;rcfg=*p->reInitEncodeParams.encodeConfig;return 0;}
static NVENCSTATUS cb(void*e,NV_ENC_CREATE_BITSTREAM_BUFFER*p){p->bitstreamBuffer=&enc_obj;return 0;}
'''+re.sub(r'\bgrd_hwaccel_nvidia_create_nvenc_session\b','old_create',fn(old,'grd_hwaccel_nvidia_create_nvenc_session'))
for n in('get_codec_guid','grd_nvenc_codec_to_string','grd_nvenc_codec_is_av1','get_av1_quantizers','get_codec_qp','get_qp_from_codec','get_n_superblocks','prepare_motion_search','set_hint_counts','enable_picture_memory','apply_low_latency_preset','create_nvenc_session','create_nvenc_session_with_fallback','compare_newest_first','release_encode_session','grd_hwaccel_nvidia_free_nvenc_session','grd_hwaccel_nvidia_create_nvenc_session','replace_nvenc_session','grd_hwaccel_nvidia_set_codec','grd_hwaccel_nvidia_restart_nvenc_session','grd_hwaccel_nvidia_set_constant_qp'):code+=fn(new,n)
k=new.index('static const uint8_t av1_quantizers');code=code.replace('static const uint8_t *\nget_av1_quantizers',new[k:new.index('MIN_QP 18',k)+10]+'static const uint8_t *\nget_av1_quantizers',1)
code+=r'''
int main(void){GrdHwAccelNvidia h={0};CudaFunctions cf={0};h.cu_module_motion_utils=(CUmodule)1;h.cuda_funcs=&cf;h.encode_sessions=g_hash_table_new_full(NULL,NULL,NULL,(GDestroyNotify)nvenc_encode_session_free);NV_ENCODE_API_FUNCTION_LIST*f=&h.nvenc_api;f->nvEncOpenEncodeSessionEx=op;f->nvEncGetEncodePresetConfigEx=pc;f->nvEncInitializeEncoder=in;f->nvEncCreateBitstreamBuffer=cb;f->nvEncReconfigureEncoder=rec;f->nvEncGetEncodeCaps=caps;
 uint32_t id;uint16_t w,x;GrdNvencCodec codec=GRD_NVENC_CODEC_H264;NV_ENC_INITIALIZE_PARAMS i1;NV_ENC_CONFIG c1;NV_ENC_INITIALIZE_PARAMS i0;NV_ENC_CONFIG c0;
 g_assert(old_create(&h,&id,2752,2064,&w,&x,60)&&w==2752&&x==2112);i0=ip;c0=cfg;
#define NEW grd_hwaccel_nvidia_create_nvenc_session(&h,&id,codec,2752,2064,&w,&x,60)
#define SAME (!memcmp(&i0,&ip,sizeof ip)&&!memcmp(&c0,&cfg,sizeof cfg))
 g_assert(NEW&&!SAME);GUID p4=NV_ENC_PRESET_P4_GUID;NV_ENC_RC_PARAMS*r=&cfg.rcParams;
 g_assert(!memcmp(&ip.presetGUID,&p4,sizeof p4)&&ip.tuningInfo==NV_ENC_TUNING_INFO_ULTRA_LOW_LATENCY&&r->rateControlMode==NV_ENC_PARAMS_RC_VBR&&r->targetQuality==22&&!r->averageBitRate&&!r->maxBitRate&&!r->vbvBufferSize&&!r->multiPass&&!r->enableAQ&&!r->enableLookahead&&r->zeroReorderDelay&&cfg.gopLength==NVENC_INFINITE_GOPLENGTH&&cfg.frameIntervalP==1&&cfg.encodeCodecConfig.h264Config.idrPeriod==NVENC_INFINITE_GOPLENGTH&&cfg.encodeCodecConfig.h264Config.h264VUIParameters.videoFullRangeFlag&&cfg.encodeCodecConfig.h264Config.maxNumRefFrames==3);puts("PASS: P4 参数正确，画质目标、无限 GOP 和颜色信息保留");
 fail_preset=1;opened=closed=0;g_assert(NEW&&SAME&&opened==2&&closed==1);fail_preset=0;fail_init_preset=1;opened=closed=0;g_assert(NEW&&SAME&&opened==2&&closed==1);puts("PASS: 预设或初始化失败时退回原参数，且不泄漏会话");
 fail_init_preset=0;
#define CNT g_hash_table_size(h.encode_sessions)
 g_assert(NEW&&!SAME);uint32_t n=CNT;fail_all=1;opened=closed=0;g_assert(!grd_hwaccel_nvidia_restart_nvenc_session(&h,id)&&opened==2&&closed==3&&!g_hash_table_lookup(h.encode_sessions,GUINT_TO_POINTER(id))&&CNT==n-1);fail_all=0;g_assert(!grd_hwaccel_nvidia_restart_nvenc_session(&h,id)&&!grd_hwaccel_nvidia_set_codec(&h,id,codec,0)&&!grd_hwaccel_nvidia_set_constant_qp(&h,id,30)&&opened==2);grd_hwaccel_nvidia_free_nvenc_session(&h,id);g_assert(CNT==n-1);puts("PASS: 重建失败时会话没有编码器，之后各步都返回失败、不崩溃，不泄漏");
#define QP(q) grd_hwaccel_nvidia_set_constant_qp(&h,id,q)
 g_assert(NEW);{NV_ENC_CONFIG want=cfg;want.rcParams.rateControlMode=NV_ENC_PARAMS_RC_CONSTQP;want.rcParams.targetQuality=0;want.rcParams.constQP=(NV_ENC_QP){30,30,30};
 g_assert(QP(30)&&nrec==1&&!rp.resetEncoder&&!rp.forceIDR&&!memcmp(&want,&rcfg,sizeof want));ip.encodeConfig=rp.reInitEncodeParams.encodeConfig;g_assert(!memcmp(&ip,&rp.reInitEncodeParams,sizeof ip));g_assert(QP(30)&&nrec==1&&QP(18)&&nrec==2&&rcfg.rcParams.constQP.qpInterP==18);
 fail_rec=1;g_assert(!QP(22)&&nrec==3);fail_rec=0;ip.encodeConfig=NULL;i1=ip;c1=cfg;n=CNT;opened=closed=0;g_assert(grd_hwaccel_nvidia_restart_nvenc_session(&h,id)&&opened==1&&closed==1&&CNT==n&&!memcmp(&i1,&ip,sizeof ip)&&!memcmp(&c1,&cfg,sizeof cfg));
 NvEncEncodeSession*q=g_hash_table_lookup(h.encode_sessions,GUINT_TO_POINTER(id));g_assert(!q->constant_qp&&ip.tuningInfo);fail_all=1;g_assert(QP(20));g_assert(!grd_hwaccel_nvidia_restart_nvenc_session(&h,id)&&!g_hash_table_contains(h.encode_sessions,GUINT_TO_POINTER(id)));fail_all=0;}puts("PASS: 逐帧 QP 只改码率控制、不要求关键帧；重建后恢复 V3 参数");
 {codec=GRD_NVENC_CODEC_HEVC;g_assert(NEW&&x==2112);uint32_t hid=id;n=CNT;NV_ENC_CONFIG_HEVC*v=&cfg.encodeCodecConfig.hevcConfig;NV_ENC_RC_PARAMS*r=&cfg.rcParams;
 g_assert(!memcmp(&ip.encodeGUID,&NV_ENC_CODEC_HEVC_GUID,16)&&!memcmp(&pguid,&NV_ENC_CODEC_HEVC_GUID,16)&&!memcmp(&cfg.profileGUID,&NV_ENC_HEVC_PROFILE_MAIN_GUID,16)&&v->idrPeriod==NVENC_INFINITE_GOPLENGTH&&cfg.gopLength==NVENC_INFINITE_GOPLENGTH&&v->chromaFormatIDC==1&&v->maxNumRefFramesInDPB==5&&v->hevcVUIParameters.videoFullRangeFlag&&v->hevcVUIParameters.colourMatrix==1&&r->rateControlMode==NV_ENC_PARAMS_RC_VBR&&r->targetQuality==22&&cfg.frameIntervalP==1&&ip.encodeHeight==2112&&ip.darHeight==2064);puts("PASS: HEVC 会话参数正确：Main、无限 GOP、全范围 BT.709、画质目标不变");
 g_assert(QP(30)&&rcfg.rcParams.constQP.qpInterP==30&&rcfg.encodeCodecConfig.hevcConfig.idrPeriod==NVENC_INFINITE_GOPLENGTH&&!memcmp(&rp.reInitEncodeParams.encodeGUID,&NV_ENC_CODEC_HEVC_GUID,16)&&!rp.forceIDR);
#define IS(g) (!memcmp(&ip.encodeGUID,&g,16))
 g_assert(grd_hwaccel_nvidia_restart_nvenc_session(&h,id)&&IS(NV_ENC_CODEC_HEVC_GUID)&&ip.tuningInfo);
 g_assert(grd_hwaccel_nvidia_set_codec(&h,id,GRD_NVENC_CODEC_H264,0)&&IS(NV_ENC_CODEC_H264_GUID)&&!memcmp(&i1,&ip,sizeof ip)&&!memcmp(&c1,&cfg,sizeof cfg)&&grd_hwaccel_nvidia_restart_nvenc_session(&h,id)&&IS(NV_ENC_CODEC_H264_GUID)&&grd_hwaccel_nvidia_set_codec(&h,id,GRD_NVENC_CODEC_HEVC,0)&&IS(NV_ENC_CODEC_HEVC_GUID)&&id==hid&&CNT==n);puts("PASS: 编码格式可在运行中切换，重建时保持当前格式，切回 H.264 与 V3.5 参数相同");
 g_assert(grd_hwaccel_nvidia_set_codec(&h,id,GRD_NVENC_CODEC_H264,0));fail_hevc=1;opened=closed=0;g_assert(!grd_hwaccel_nvidia_set_codec(&h,id,GRD_NVENC_CODEC_HEVC,0)&&!g_hash_table_contains(h.encode_sessions,GUINT_TO_POINTER(id))&&opened==2&&closed==3&&CNT==n-1&&!NEW&&CNT==n-1);fail_hevc=0;codec=GRD_NVENC_CODEC_H264;puts("PASS: HEVC 不可用时返回失败，不泄漏会话");}
 {id=0;codec=GRD_NVENC_CODEC_HEVC;g_assert(NEW&&!motion_cpu_alive);i1=ip;c1=cfg;
#define SES ((NvEncEncodeSession*)g_hash_table_lookup(h.encode_sessions,GUINT_TO_POINTER(id)))
#define MO(m) grd_hwaccel_nvidia_set_codec(&h,id,codec,m)
 max_ltr=0;g_assert(MO(GRD_NVENC_MOTION_HINTS)&&motion_cpu_alive==1&&ip.enableExternalMEHints&&ip.maxMEHintCountsPerBlock[0].numCandsPerBlk16x16==1&&SES->motion==GRD_NVENC_MOTION_HINTS);
 ip.enableExternalMEHints=0;ip.maxMEHintCountsPerBlock[0].numCandsPerBlk16x16=0;g_assert(!memcmp(&i1,&ip,sizeof ip)&&!memcmp(&c1,&cfg,sizeof cfg));
 g_assert(QP(30)&&rp.reInitEncodeParams.enableExternalMEHints&&rp.reInitEncodeParams.maxMEHintCountsPerBlock[0].numCandsPerBlk16x16==1&&!rp.forceIDR);
 g_assert(grd_hwaccel_nvidia_restart_nvenc_session(&h,id)&&SES->motion==GRD_NVENC_MOTION_HINTS&&motion_cpu_alive==1);
 g_assert(MO(GRD_NVENC_MOTION_WATCH)&&!ip.enableExternalMEHints&&SES->motion==GRD_NVENC_MOTION_WATCH&&motion_cpu_alive==1&&MO(GRD_NVENC_MOTION_OFF)&&!motion_cpu_alive&&!memcmp(&i1,&ip,sizeof ip)&&!memcmp(&c1,&cfg,sizeof cfg));
 fail_hints=1;g_assert(MO(GRD_NVENC_MOTION_HINTS)&&SES->motion==GRD_NVENC_MOTION_OFF&&!motion_cpu_alive&&!memcmp(&i1,&ip,sizeof ip));fail_hints=0;
 motion_cpu_fail=1;g_assert(MO(GRD_NVENC_MOTION_HINTS)&&SES->motion==GRD_NVENC_MOTION_OFF&&!motion_cpu_alive&&!memcmp(&i1,&ip,sizeof ip));motion_cpu_fail=0;
 max_ltr=7;NV_ENC_CONFIG_HEVC*v=&cfg.encodeCodecConfig.hevcConfig;g_assert(MO(GRD_NVENC_MOTION_HINTS)&&SES->has_memory&&SES->memory_vectors&&v->enableLTR&&v->ltrNumFrames==4&&SES->memory.n_pictures==4&&!v->ltrTrustMode&&v->maxNumRefFramesInDPB==6&&motion_cpu_alive==1);g_assert(QP(30)&&rcfg.encodeCodecConfig.hevcConfig.enableLTR&&rcfg.encodeCodecConfig.hevcConfig.maxNumRefFramesInDPB==6);
 fail_ltr=1;g_assert(grd_hwaccel_nvidia_restart_nvenc_session(&h,id)&&!SES->has_memory&&!v->enableLTR&&v->maxNumRefFramesInDPB==5&&SES->motion==GRD_NVENC_MOTION_HINTS&&motion_cpu_alive==1);fail_ltr=0;max_ltr=2;g_assert(grd_hwaccel_nvidia_restart_nvenc_session(&h,id)&&!SES->has_memory&&!v->enableLTR);max_ltr=7;g_assert(MO(GRD_NVENC_MOTION_OFF)&&!SES->has_memory&&!v->enableLTR&&!memcmp(&c1,&cfg,sizeof cfg));codec=GRD_NVENC_CODEC_H264;g_assert(MO(GRD_NVENC_MOTION_HINTS)&&!SES->has_memory);codec=GRD_NVENC_CODEC_HEVC;g_assert(MO(GRD_NVENC_MOTION_OFF));puts("PASS: 画面记忆参数正确；不支持或初始化失败时退回不记忆，滚动提示保留；H.264 不启用");codec=GRD_NVENC_CODEC_H264;}puts("PASS: 运动提示只多加提示参数，改 QP 和重建时保留；不支持或内存不足时退回无提示，不泄漏");
 {codec=GRD_NVENC_CODEC_AV1;g_assert(NEW&&x==2112&&w==2752);NV_ENC_CONFIG_AV1*v=&cfg.encodeCodecConfig.av1Config;NV_ENC_RC_PARAMS*r=&cfg.rcParams;
 g_assert(IS(NV_ENC_CODEC_AV1_GUID)&&!memcmp(&cfg.profileGUID,&NV_ENC_AV1_PROFILE_MAIN_GUID,16)&&v->idrPeriod==NVENC_INFINITE_GOPLENGTH&&cfg.gopLength==NVENC_INFINITE_GOPLENGTH&&v->chromaFormatIDC==1&&v->repeatSeqHdr&&v->colorRange==1&&v->colorPrimaries==1&&v->transferCharacteristics==1&&v->matrixCoefficients==1&&v->inputBitDepth==NV_ENC_BIT_DEPTH_8&&v->outputBitDepth==NV_ENC_BIT_DEPTH_8&&!v->enableLTR&&!v->outputAnnexBFormat&&r->targetQuality==14&&ip.tuningInfo);
 g_assert(MO(GRD_NVENC_MOTION_HINTS)&&motion_cpu_alive==1&&ip.enableExternalMEHints&&ip.maxMEHintCountsPerBlock[0].numCandsPerSb==4&&!ip.maxMEHintCountsPerBlock[0].numCandsPerBlk16x16&&SES->has_memory&&v->enableLTR&&v->ltrNumFrames==6&&SES->memory.n_pictures==6);puts("PASS: AV1 会话参数与显卡预检时一致：Main、8 位、全范围 BT.709、六张画面记忆、每块四条提示");
 for(int k=3;k<=8;k++){max_ltr=k;int want=k<4?0:k>6?6:k;g_assert(grd_hwaccel_nvidia_restart_nvenc_session(&h,id)&&SES->has_memory==(want>0)&&v->enableLTR==(want>0)&&(int)v->ltrNumFrames==want&&SES->memory.n_pictures==want);}max_ltr=7;puts("PASS: 显卡最多能保留 3 到 8 张时，AV1 分别记 0、4、5、6、6、6 张");g_assert(MO(GRD_NVENC_MOTION_OFF)&&MO(GRD_NVENC_MOTION_HINTS));
 int last=0;for(int q=18;q<=42;q++){g_assert(QP(q)&&!rp.forceIDR);int c=rcfg.rcParams.constQP.qpInterP;g_assert(c>last&&c==(int)rcfg.rcParams.constQP.qpIntra&&(int)get_qp_from_codec(codec,c)==q);last=c;}g_assert(QP(18)&&rcfg.rcParams.constQP.qpInterP==36&&QP(28)&&rcfg.rcParams.constQP.qpInterP==106&&get_codec_qp(codec,5)==36&&get_codec_qp(codec,51)==192&&get_qp_from_codec(codec,0)==18&&get_qp_from_codec(codec,255)==42&&get_qp_from_codec(GRD_NVENC_CODEC_HEVC,51)==51&&get_codec_qp(GRD_NVENC_CODEC_H264,5)==5);puts("PASS: 画质档位换算单调，来回换算不变；H.264 和 HEVC 不受影响");
 g_assert(MO(GRD_NVENC_MOTION_OFF)&&!motion_cpu_alive);codec=GRD_NVENC_CODEC_HEVC;g_assert(MO(GRD_NVENC_MOTION_HINTS)&&IS(NV_ENC_CODEC_HEVC_GUID)&&ip.maxMEHintCountsPerBlock[0].numCandsPerBlk16x16==1&&!ip.maxMEHintCountsPerBlock[0].numCandsPerSb);codec=GRD_NVENC_CODEC_AV1;g_assert(MO(GRD_NVENC_MOTION_HINTS)&&IS(NV_ENC_CODEC_AV1_GUID)&&MO(GRD_NVENC_MOTION_OFF));puts("PASS: AV1 和 HEVC 可在运行中来回切换");
 {codec=GRD_NVENC_CODEC_AV1;g_assert(MO(GRD_NVENC_MOTION_HINTS));i1=ip;c1=cfg;codec=GRD_NVENC_CODEC_AV1_10BIT;n=CNT;g_assert(!MO(GRD_NVENC_MOTION_HINTS)&&!SES&&!NEW&&CNT==n-1);h.cu_bgrx_to_yuv420_10bit=(CUfunction)&h;g_assert(NEW);
 g_assert(MO(GRD_NVENC_MOTION_HINTS)&&SES->codec==codec&&SES->has_memory&&v->inputBitDepth==NV_ENC_BIT_DEPTH_10&&v->outputBitDepth==NV_ENC_BIT_DEPTH_10);v->inputBitDepth=v->outputBitDepth=NV_ENC_BIT_DEPTH_8;g_assert(!memcmp(&i1,&ip,sizeof ip)&&!memcmp(&c1,&cfg,sizeof cfg));
 static const struct{int eight,same;}m[]={{36,46},{41,50},{46,54},{52,59},{59,66},{93,93},{145,145}};int last=0;for(int q=18;q<=42;q++){g_assert(QP(q)&&!rp.forceIDR);int c=rcfg.rcParams.constQP.qpInterP,e=get_codec_qp(GRD_NVENC_CODEC_AV1,q);g_assert(c>last&&c>=e&&(q<26||c==e)&&(int)get_qp_from_codec(codec,c)==q&&rcfg.encodeCodecConfig.av1Config.outputBitDepth==NV_ENC_BIT_DEPTH_10);last=c;for(guint j=0;j<G_N_ELEMENTS(m);j++)if(m[j].eight==e)g_assert(c<=m[j].same);}
 g_assert(grd_hwaccel_nvidia_restart_nvenc_session(&h,id)&&v->outputBitDepth==NV_ENC_BIT_DEPTH_10);codec=GRD_NVENC_CODEC_AV1;g_assert(MO(GRD_NVENC_MOTION_HINTS)&&!memcmp(&i1,&ip,sizeof ip)&&!memcmp(&c1,&cfg,sizeof cfg)&&MO(GRD_NVENC_MOTION_OFF));puts("PASS: 10 位会话只改位数，其余参数与 8 位相同；画质档位不低于实测的同等画质；没有 10 位内核时不启用；可来回切换");}
 fail_init_preset=fail_av1=1;fail_all=1;n=CNT;g_assert(!NEW&&CNT==n);fail_all=fail_init_preset=fail_av1=0;codec=GRD_NVENC_CODEC_H264;}
 fail_all=0;g_hash_table_remove_all(h.encode_sessions);g_assert(!h.retired_sessions);{order=g_string_new(NULL);h.next_encoder_serial=1;codec=GRD_NVENC_CODEC_H264;uint32_t a,b,c;
#define FREE(x) grd_hwaccel_nvidia_free_nvenc_session(&h,x)
#define RE(x) g_assert(grd_hwaccel_nvidia_restart_nvenc_session(&h,x))
#define ORDER(t) do{if(strcmp(order->str,t)){puts(order->str);g_assert_not_reached();}g_string_set_size(order,0);}while(0)
 g_assert(NEW);a=id;RE(a);ORDER("+1-1+2");/* 新会话建好，旧会话才结束 */g_assert(NEW);b=id;RE(b);ORDER("+3-3+4");FREE(a);ORDER("");RE(b);ORDER("-4-2+5");
 g_assert(NEW);c=id;FREE(b);g_assert(NEW);a=id;FREE(c);ORDER("+6+7");FREE(a);ORDER("-7-6-5");g_assert(!CNT&&!h.retired_sessions);
 /* 旧会话还在用时换编码器 */g_assert(NEW);a=id;g_assert(NEW);b=id;RE(a);ORDER("+8+9+10");FREE(b);ORDER("");FREE(a);ORDER("-10-9-8");g_assert(!CNT&&!h.retired_sessions);order=NULL;puts("PASS: 换编码器先销毁旧的；还有更新的编码器时，旧的等它销毁后再销毁，全部结束后不留");}
 fail_all=1;g_assert(!NEW);puts("PASS: 全部失败时与旧版一样返回失败");return 0;}
'''
with tempfile.TemporaryDirectory() as t:
    sp.run(['gcc','-I/work/t','-I/work/source/src','-I/work/test','-O2','-Wall','-Wno-unused','-o',t+'/t','-x','c','-','/work/test/motion-cpu.c','/work/source/src/grd-rdp-picture-memory.c','/work/source/src/grd-rdp-motion.c','-lm',*sp.check_output(['pkg-config','--cflags','--libs','gio-2.0','ffnvcodec'],text=True).split()],input=code,text=True,check=True); sys.exit(sp.run([t+'/t']).returncode)
