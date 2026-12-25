"""抽取真实的 surface renderer 与画面管线函数，配合真实 TCP、GLib 主循环、cairo 区域和控制器，测试停手后补清晰。"""
from pathlib import Path
import subprocess as sp, sys, tempfile
d=Path(sys.argv[1]);src=(d/'grd-rdp-surface-renderer.c').read_text();pipe=(d/'grd-rdp-dvc-graphics-pipeline.c').read_text()
def func(n,s=src):
    k=s.index('\n'+n+' (');return s[s.rfind('\n',0,k)+1:s.index('\n}',k)+2]+'\n'
defs=src[src.index('#define FRAME_UPGRADE_DELAY_US'):src.index('typedef enum')]
code=r'''
#include <gio/gio.h>
#include <cairo/cairo.h>
#include <sys/ioctl.h>
#include <linux/sockios.h>
#include <linux/tcp.h>
#include <linux/inet_diag.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <stdio.h>
#include "grd-rdp-frame-governor.h"
typedef GSocketConnection GrdSessionRdp,GrdRdpRenderer;
typedef int GrdRdpLegacyBuffer,GrdRdpRenderContext,GrdRdpDamageDetectorCuda;typedef struct{int hwaccel_nvidia;}GrdRdpDvcGraphicsPipeline;typedef struct{uint32_t encode_session_id;}HWAccelContext;
typedef struct{void*pending_framebuffer;int*detector;struct{int64_t ready_us,start_us;}trace;struct{gboolean control_qp,restart_encoder,sharpening,drained;GrdRdpFrameGovernor governor;cairo_region_t*coarse_region;}flow;}GrdRdpSurface;
typedef struct{GMutex render_mutex;GHashTable*assigned_frame_slots;void*pending_buffer;GrdRdpRenderer*renderer;GrdRdpSurface*rdp_surface;GSource*sharpen_source;gboolean graphics_subsystem_failed;gint inflight,max_inflight,transfer_rate;}GrdRdpSurfaceRenderer;
#define GRD_RDP_ACQUIRE_CONTEXT_FLAG_RETAIN_OR_NULL 1
#define GRD_RDP_DAMAGE_DETECTOR_CUDA(x) (x)
#define grd_rdp_renderer_get_session(r) (r)
#define grd_session_rdp_get_socket_connection(r) (r)
static gboolean remembered;static int busy,ctx=1,last=5,*lastp=&last,encoded,failed,released,acq,rec_fail;static uint32_t qps[32];static int areas[32];
#define grd_session_rdp_output_busy(r) (busy)
#define grd_rdp_renderer_try_acquire_render_context(r,s,f) (ctx?(acq++,&ctx):NULL)
#define grd_rdp_renderer_release_render_context(r,c) ((void)released++)
#define grd_rdp_damage_detector_cuda_get_last_framebuffer(d) (lastp)
#define handle_graphics_subsystem_failure(r) ((void)failed++)
#define grd_hwaccel_nvidia_set_constant_qp(h,i,q) (!rec_fail)
static void grd_rdp_legacy_buffer_release(void*b){}
'''+defs
for n in ['get_region_area','apply_frame_qp','track_picture_quality']:code+=func(n,pipe)
code+=r'''
#define W 2752
#define H 2064
/* 与管线相同的顺序：选 QP、编码、更新画质与区域 */
static void encode(GrdRdpSurface*s,cairo_region_t*region,uint32_t vbr_qp,uint32_t bytes){
 GrdRdpDvcGraphicsPipeline p={0};HWAccelContext h={0};uint32_t px=s->flow.sharpening?0:get_region_area(region),q=apply_frame_qp(&p,&h,s,px,0,W*H,remembered);
 track_picture_quality(s,region,px,0,W*H,bytes,q?q:vbr_qp);qps[encoded]=q;areas[encoded++]=get_region_area(region);cairo_region_destroy(region);}
static gboolean grd_rdp_renderer_render_frame(void*r,GrdRdpSurface*s,void*c,int*b){g_assert(s->flow.sharpening&&b==lastp&&s->flow.coarse_region);encode(s,cairo_region_copy(s->flow.coarse_region),0,40000);return TRUE;}
'''
for n in ['source_dispatch','grd_rdp_surface_renderer_reset','sample_congestion_control','sample_link','schedule_sharpening','maybe_sharpen_frame']:code+=func(n)
code+=r'''
static GSourceFuncs funcs={.dispatch=source_dispatch};
static void pump(int ms){gint64 e=g_get_monotonic_time()+ms*1000;do{while(g_main_context_iteration(NULL,FALSE));g_usleep(500);}while(g_get_monotonic_time()<e);}
static GrdRdpSurface s;static GrdRdpSurfaceRenderer r;static cairo_region_t*rect(int x,int y,int w,int h){return cairo_region_create_rectangle(&(cairo_rectangle_int_t){x,y,w,h});}
#define G s.flow.governor
/* 拥塞时在两块不同区域滚动，最后停在 QP qp */
static void coarse(int qp){encoded=0;grd_rdp_surface_renderer_reset(&r);G.capacity=4e6;G.constrained_until_us=g_get_monotonic_time()+10*G_USEC_PER_SEC;G.has_complexity=TRUE;G.picture_qp=18;
 G.complexity=qp/12.+log2(280000./(1000*1000));encode(&s,rect(0,0,1000,1000),0,280000);g_assert(qps[0]==qp);G.complexity=qp/12.+log2(280000./(1000*1000));encode(&s,rect(1500,0,1000,1000),0,280000);encoded=0;schedule_sharpening(&r);}
int main(void){
 int l=socket(AF_INET,SOCK_STREAM,0),f=socket(AF_INET,SOCK_STREAM,0),n=4096;struct sockaddr_in a={.sin_family=AF_INET,.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};socklen_t len=sizeof a;
 setsockopt(l,SOL_SOCKET,SO_RCVBUF,&n,sizeof n);g_assert(!bind(l,(void*)&a,len)&&!listen(l,1)&&!getsockname(l,(void*)&a,&len)&&!connect(f,(void*)&a,len));
 int peer=accept(l,NULL,NULL);n=1<<20;setsockopt(f,SOL_SOCKET,SO_SNDBUF,&n,sizeof n);GSocket*k=g_socket_new_from_fd(f,NULL);
 r=(GrdRdpSurfaceRenderer){.renderer=g_socket_connection_factory_create_connection(k),.rdp_surface=&s,.max_inflight=2,.assigned_frame_slots=g_hash_table_new(NULL,NULL)};
 r.sharpen_source=g_source_new(&funcs,sizeof(GSource));g_source_set_callback(r.sharpen_source,maybe_sharpen_frame,&r,NULL);g_source_set_ready_time(r.sharpen_source,-1);g_source_attach(r.sharpen_source,NULL);
 coarse(32);pump(400);g_assert(!encoded);s.flow.control_qp=TRUE;puts("PASS: 功能关闭时不补发");
 coarse(32);pump(110);g_assert(!encoded);pump(300);g_assert(encoded==3&&qps[0]==26&&qps[1]==20&&qps[2]==18);for(int i=0;i<encoded;i++)g_assert(areas[i]==2000000);g_assert(!s.flow.coarse_region);pump(300);printf("PASS: 停手 0.15 秒后分步补清晰，QP");for(int i=0;i<encoded;i++)printf(" %u",qps[i]);puts("，覆盖两块模糊区域，达到后停止");
 G.constrained_until_us=0;coarse(32);G.constrained_until_us=0;pump(350);g_assert(encoded==1&&qps[0]==18);puts("PASS: 网络不拥塞时一步到位");
 int pend=1;coarse(32);s.pending_framebuffer=&pend;pump(400);g_assert(!encoded);s.pending_framebuffer=NULL;pump(100);g_assert(encoded>=3);puts("PASS: 新画面优先");
 coarse(32);pump(155);int e0=encoded;g_assert(e0>=1&&s.flow.coarse_region);G.last_large_us=g_get_monotonic_time();schedule_sharpening(&r);e0=encoded;pump(110);g_assert(encoded==e0);puts("PASS: 新的大面积变化立即中断补发");
 busy=1;coarse(32);pump(400);g_assert(!encoded);busy=0;r.inflight=2;pump(100);g_assert(!encoded);r.inflight=1;pump(100);g_assert(encoded>=3);r.inflight=0;puts("PASS: 在途帧数满时等待；小动画的帧还在路上时照样补");
 static char data[262144];int c=send(f,data,sizeof data,0);coarse(32);pump(400);g_assert(!encoded);g_assert(recv(peer,data,c,MSG_WAITALL)==c);pump(150);g_assert(encoded>=3);puts("PASS: 真实 TCP 积压时等待，排空后补发");
 /* 小变化：等待期内沿用当前画质；到期后顺带补清晰并显示全部模糊区域 */
 coarse(32);s.flow.drained=TRUE;encode(&s,rect(0,0,64,64),0,2000);g_assert(qps[0]==32&&areas[0]==4096);G.last_large_us-=300000;encode(&s,rect(0,0,64,64),0,2000);g_assert(qps[1]==26&&areas[1]==2000000);s.flow.drained=FALSE;encode(&s,rect(0,0,64,64),0,2000);g_assert(qps[2]==26);puts("PASS: 光标等小变化不会触发整屏重发");
 /* 切回记住的画面：剩下的变化很小时直接用最高画质，也不再补发；剩下的仍很大时照常选 QP */
 coarse(32);remembered=TRUE;s.flow.drained=FALSE;encode(&s,rect(0,0,200,200),0,15000);g_assert(qps[0]==18&&areas[0]==2000000&&!s.flow.coarse_region);pump(300);g_assert(encoded==1);coarse(32);encode(&s,rect(0,0,2000,2000),0,600000);g_assert(qps[0]>18&&s.flow.coarse_region);remembered=FALSE;puts("PASS: 切回记住的画面时直接是最高画质");
 coarse(32);grd_rdp_surface_renderer_reset(&r);lastp=NULL;pump(400);g_assert(!encoded&&!s.flow.coarse_region);coarse(32);pump(400);g_assert(!encoded&&acq==released);lastp=&last;ctx=0;coarse(32);pump(400);g_assert(!encoded);ctx=1;puts("PASS: 改分辨率、流销毁、暂停输出时安全返回");
 coarse(32);encoded=0;rec_fail=1;s.flow.restart_encoder=FALSE;encode(&s,rect(0,0,2000,2000),25,300000);g_assert(!qps[0]&&!s.flow.control_qp&&s.flow.restart_encoder);rec_fail=0;puts("PASS: 改 QP 失败时交还编码器");g_assert(!failed);return 0;}
'''
with tempfile.TemporaryDirectory() as t:
    sp.run(['gcc','-Wall','-Wno-unused','-Wno-parentheses','-I/work/t','-I',str(d),'-o',t+'/t','-x','c','-',str(d/'grd-rdp-frame-governor.c'),'-lm',*sp.check_output(['pkg-config','--cflags','--libs','gio-2.0','cairo'],text=True).split()],input='#include <math.h>\n'+code,text=True,check=True)
    sys.exit(sp.run([t+'/t'],timeout=40,env={'XDG_RUNTIME_DIR':t,'PATH':'/usr/bin'}).returncode)
