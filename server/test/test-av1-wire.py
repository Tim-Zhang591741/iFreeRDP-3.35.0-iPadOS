"""用系统实际的 libfreerdp-server 发送 AV1 帧，截下写入通道的数据，再用 FreeRDP 3.35 客户端的真实代码读回，核对区域和码流逐字节一致。"""
import subprocess as sp,sys,tempfile
client=open(sys.argv[1]).read()
def cfn(n):
    k=client.index('static UINT '+n+'(');return client[k:client.index('\n}\n',k)+3]
code=r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <freerdp/config.h>
#include <freerdp/freerdp.h>
#include <freerdp/channels/rdpgfx.h>
#include <freerdp/server/rdpgfx.h>
#include <freerdp/codec/zgfx.h>
#include <winpr/stream.h>
#include <winpr/wtsapi.h>
#ifndef WINPR_C_ARRAY_INIT
#define WINPR_C_ARRAY_INIT {0}
#endif
/* 通道没有真的打开，截在压缩之前 */
static BYTE*sent;static size_t n_sent;
int zgfx_compress_to_stream(ZGFX_CONTEXT*z,wStream*d,const BYTE*b,UINT32 n,UINT32*f){sent=realloc(sent,n);memcpy(sent,b,n);n_sent=n;return Stream_EnsureRemainingCapacity(d,1)?0:-1;}
BOOL WINAPI WTSVirtualChannelWrite(HANDLE h,PCHAR b,ULONG n,PULONG w){*w=n;return TRUE;}
static BYTE*unwrap(size_t*n){BYTE*o=malloc(n_sent);memcpy(o,sent,*n=n_sent);return o;}
typedef struct{struct{wLog*log;}base;}RDPGFX_PLUGIN;
#define RDPGFX_MAX_META_REGION_COUNT 139264
#define free_h264_metablock free_meta
static RDPGFX_AVC420_BITMAP_STREAM want;static int got;
static void free_h264_metablock(RDPGFX_H264_METABLOCK*m){free(m->regionRects);free(m->quantQualityVals);}
static UINT rdpgfx_read_rect16(wStream*s,RECTANGLE_16*r){Stream_Read_UINT16(s,r->left);Stream_Read_UINT16(s,r->top);Stream_Read_UINT16(s,r->right);Stream_Read_UINT16(s,r->bottom);return 0;}
static UINT logSurfaceCommand(RDPGFX_PLUGIN*g,RDPGFX_SURFACE_COMMAND*c){const RDPGFX_AVC420_BITMAP_STREAM*h=c->extra;assert(h->meta.numRegionRects==want.meta.numRegionRects&&!memcmp(h->meta.regionRects,want.meta.regionRects,8*h->meta.numRegionRects)&&h->length==want.length&&!memcmp(h->data,want.data,h->length));got++;return 0;}
'''+cfn('rdpgfx_read_h264_metablock').replace("(gfx->base.log, s, regionRect, FALSE)","(s, regionRect)")+cfn('rdpgfx_decode_AVC420')+r'''
int main(void){
 RdpgfxServerContext*c=rdpgfx_server_context_new((HANDLE)1);assert(c);RDPGFX_CAPSET cs={RDPGFX_CAPVERSION_FRDP_1,4,0x20000400};RDPGFX_CAPS_CONFIRM_PDU cc={&cs};assert(!c->CapsConfirm(c,&cc));
 size_t n;BYTE*u=unwrap(&n);UINT32 v[3];assert(n==20);memcpy(v,u+8,12);assert(v[0]==0x00010000&&v[1]==4&&v[2]==0x20000400);free(u);puts("PASS: 系统库按原样确认 AV1 能力和标志");
 RDPGFX_PLUGIN g={.base.log=WLog_Get("t")};
 for(int r=1;r<=200;r+=r<4?1:49)for(int len=3;len<=1500000;len=len*13+5){RECTANGLE_16*q=calloc(r,8);RDPGFX_H264_QUANT_QUALITY*k=calloc(r,sizeof*k);BYTE*d=malloc(len);for(int i=0;i<len;i++)d[i]=rand();for(int i=0;i<r;i++){q[i]=(RECTANGLE_16){i,i*3,2752-i,2064-i};k[i].qp=22;k[i].p=i&1;k[i].qualityVal=100;}
  want=(RDPGFX_AVC420_BITMAP_STREAM){.meta={r,q,k},.length=len,.data=d};RDPGFX_SURFACE_COMMAND m={.surfaceId=3,.codecId=RDPGFX_CODECID_AV1,.format=PIXEL_FORMAT_BGRX32,.right=2752,.bottom=2064,.extra=&want};
  n_sent=0;assert(!c->SurfaceCommand(c,&m));u=unwrap(&n);UINT16 id,sid,codec;UINT32 pl,bl;memcpy(&id,u,2);memcpy(&pl,u+4,4);memcpy(&sid,u+8,2);memcpy(&codec,u+10,2);memcpy(&bl,u+21,4);assert(id==1&&pl==n&&sid==3&&codec==1&&bl==n-25);
  RDPGFX_SURFACE_COMMAND x={.data=u+25,.length=bl,.codecId=codec};int b=got;assert(rdpgfx_decode_AVC420(&g,&x)==CHANNEL_RC_OK&&got==b+1);free(u);free(q);free(k);free(d);}
 printf("PASS: %d 组 AV1 数据经系统库发出，由客户端代码完整读回\n",got);return 0;}
'''
with tempfile.TemporaryDirectory() as t:
    sp.run(['gcc','-std=gnu23','-Wall','-Wno-unused','-rdynamic','-o',t+'/t','-x','c','-','-lfreerdp-server3',*sp.check_output(['pkg-config','--cflags','--libs','freerdp3','winpr3'],text=True).split()],input=code,text=True,check=True);sys.exit(sp.run([t+'/t']).returncode)
