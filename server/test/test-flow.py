"""Run in the GRD build environment with gcc, gio-2.0 and Linux headers."""
from pathlib import Path
import subprocess as sp, sys, tempfile
srcdir=Path(sys.argv[1]).parent
no_link=sys.argv[2:]==['nolink'] # 取不到 TCP 状态时，只看还没交给网络的字节数
src=Path(sys.argv[1]).read_text()
def func(name):
    k=src.index('\n'+name+' (')
    return src[src.rfind('\n',0,k)+1:src.index('\n}',k)+2]+'\n'
srcs=src[src.index('#define FRAME_UPGRADE_DELAY_US'):src.index('typedef enum')]
code=r'''
#include <gio/gio.h>
#include <stdint.h>
#include <sys/ioctl.h>
#include <linux/sockios.h>
#include <sys/socket.h>
#include <linux/tcp.h>
#include <linux/inet_diag.h>
#include <errno.h>
#include <string.h>
#include <netinet/in.h>
#include "grd-rdp-frame-governor.h"
#include <unistd.h>
typedef GSocketConnection GrdSessionRdp;
typedef GSocketConnection GrdRdpRenderer;
typedef int GrdRdpBuffer,GrdRdpPwBuffer,GrdRdpRenderContext,GrdRdpAcquireContextFlags;
typedef struct {void *pending_framebuffer;struct{gint enabled;}trace;struct{gboolean control_qp,drained;GrdRdpFrameGovernor governor;}flow;} GrdRdpSurface;
typedef struct {
 GMutex render_mutex; GHashTable *registered_buffers,*assigned_frame_slots;
 GrdRdpBuffer *pending_buffer;
 GrdRdpRenderer *renderer;
 GrdRdpSurface *rdp_surface;
 GSource *render_source,*frame_upgrade_source;
 gboolean can_probe_link,graphics_subsystem_failed,pending_render_context_reset;
 gint inflight,max_inflight,frame_interval_us;GrdRdpFrameWindow window;uint32_t next_frame_bytes;gint transfer_rate;
 gint64 held_since_us,last_log_us;
 guint32 held_ack,held_output;
} GrdRdpSurfaceRenderer;
#define GRD_RDP_ACQUIRE_CONTEXT_FLAG_NONE 0
#define GRD_RDP_ACQUIRE_CONTEXT_FLAG_FORCE_RESET 1
#define grd_rdp_renderer_get_session(r) (r)
#define grd_session_rdp_get_socket_connection(r) (r)
static int fake_busy;
#define grd_session_rdp_output_busy(r) (fake_busy)
#define grd_rdp_renderer_try_acquire_render_context(r,s,f) ((int*) (s))
#define grd_rdp_renderer_release_render_context(r,c) ((void)0)
#define maybe_encode_pending_frame(r,c) g_assert_not_reached()
#define trigger_frame_upgrade_schedule(r) ((void)0)
static int delivered[64],released,nd;
static void release_pw_buffer (int *buf) {released++;}
static void handle_pending_buffer(GrdRdpSurfaceRenderer *r, int *c){
 delivered[nd++]=*r->pending_buffer;
 r->pending_buffer=NULL;
}
'''
code+=srcs
for name in ['source_dispatch','grd_rdp_surface_renderer_trigger_render_source','grd_rdp_surface_renderer_submit_buffer','grd_rdp_surface_renderer_update_inflight','sample_congestion_control','set_congestion_control','probe_link','sample_link','is_output_blocked','defer_for_transport','maybe_render_frame']:
    if '\n'+name+' (' in src:code+=func(name)
# 回环网络太快，258 KB 不算积压；按 4 MB/s 的链路验证
assert code.count('= info.tcpi_delivery_rate;')==1;code=code.replace('= info.tcpi_delivery_rate;','= MIN (info.tcpi_delivery_rate, 4000000);')
if no_link:
    a='if (sample_link (surface_renderer, &sample))';assert code.count(a)==1;code=code.replace(a,'if (FALSE)')
code+=r'''
static GSourceFuncs funcs={.dispatch=source_dispatch};
static void pump(int ms){
 gint64 end=g_get_monotonic_time()+ms*1000;
 do {while(g_main_context_iteration(NULL,FALSE));g_usleep(500);}while(g_get_monotonic_time()<end);
}
int main(void){
 int l=socket(AF_INET,SOCK_STREAM,0),f=socket(AF_INET,SOCK_STREAM,0),n=4096;
 struct sockaddr_in a={.sin_family=AF_INET,.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
 socklen_t len=sizeof a;
 g_assert(setsockopt(l,SOL_SOCKET,SO_RCVBUF,&n,sizeof n)==0);
 g_assert(bind(l,(void*)&a,len)==0 && listen(l,1)==0 && getsockname(l,(void*)&a,&len)==0);
 g_assert(connect(f,(void*)&a,len)==0);
 int peer=accept(l,NULL,NULL);g_assert(peer>=0);close(l);
 n=1024*1024;g_assert(setsockopt(f,SOL_SOCKET,SO_SNDBUF,&n,sizeof n)==0);
 GSocket *sock=g_socket_new_from_fd(f,NULL);
 GrdRdpSurface s={0};
 GrdRdpSurfaceRenderer r={.renderer=g_socket_connection_factory_create_connection(sock),.rdp_surface=&s,.max_inflight=2};
 r.registered_buffers=g_hash_table_new(NULL,NULL);r.assigned_frame_slots=g_hash_table_new(NULL,NULL);
 int b[12];for(int i=0;i<12;i++){b[i]=i;g_hash_table_insert(r.registered_buffers,b+i,b+i);}
 r.render_source=g_source_new(&funcs,sizeof(GSource));r.frame_upgrade_source=g_source_new(&funcs,sizeof(GSource));
 g_source_set_callback(r.render_source,maybe_render_frame,&r,NULL);g_source_attach(r.render_source,NULL);
 grd_rdp_surface_renderer_submit_buffer(&r,b);pump(3);g_assert(nd==1&&delivered[0]==0);
 char data[262144]={0};
 int count=send(f,data,sizeof data,0);g_assert(count>0);
 g_assert(ioctl(f,SIOCOUTQNSD,&n)==0&&n>65536);
 for(int i=1;i<=8;i++){grd_rdp_surface_renderer_submit_buffer(&r,b+i);pump(10);}
 g_print("unsent=%d, admitted while backlogged=%d, replaced=%d\n",n,nd-1,released);
 if(nd!=1||released!=7||r.pending_buffer!=b+8)return 10;
 g_assert(recv(peer,data,count,MSG_WAITALL)==count);pump(100);
 g_assert(nd==2&&delivered[1]==8&&!r.pending_buffer);
 g_hash_table_add(r.assigned_frame_slots,b);grd_rdp_surface_renderer_submit_buffer(&r,b+9);pump(5);
 g_assert(nd==2);g_hash_table_remove_all(r.assigned_frame_slots);
 grd_rdp_surface_renderer_trigger_render_source(&r);pump(5);g_assert(nd==3&&delivered[2]==9);
 grd_rdp_surface_renderer_submit_buffer(&r,b+10);pump(5);g_assert(nd==4&&delivered[3]==10);
 /* No capture while busy, wake after the simulated socket thread drains. */
 fake_busy=1;grd_rdp_surface_renderer_submit_buffer(&r,b+2);pump(25);
 if(nd!=4)return 11;
 fake_busy=0;pump(30);g_assert(nd==5&&delivered[4]==2);
 grd_rdp_surface_renderer_update_inflight(&r,2);
 grd_rdp_surface_renderer_submit_buffer(&r,b+3);pump(22);
 grd_rdp_surface_renderer_submit_buffer(&r,b+4);pump(22);
 g_assert(nd==5&&r.pending_buffer==b+4);
 grd_rdp_surface_renderer_update_inflight(&r,1);pump(5);
 g_assert(nd==6&&delivered[5]==4);
 grd_rdp_surface_renderer_update_inflight(&r,2);
 grd_rdp_surface_renderer_submit_buffer(&r,b+5);pump(20);
 g_assert(nd==6);grd_rdp_surface_renderer_update_inflight(&r,0);pump(5);
 g_assert(nd==7&&delivered[6]==5);
 grd_rdp_surface_renderer_update_inflight(&r,2);
 grd_rdp_surface_renderer_submit_buffer(&r,b+6);pump(25);
 g_assert(nd==7);r.held_since_us-=2000000;pump(30);
 g_assert(nd==8&&delivered[7]==6);
 g_print("PASS: output busy, two-frame window, suspension/reset, stall probe\n");
  /* 自适应窗口：往返长而且不排队时放宽，收窄后立即回到 2 */
 grd_rdp_surface_renderer_update_inflight(&r,2);r.window=(GrdRdpFrameWindow){.size=4,.first_delay_us=60000,.n_first=8};grd_rdp_surface_renderer_update_inflight(&r,3);g_assert(r.max_inflight==4);
 grd_rdp_surface_renderer_submit_buffer(&r,b+7);pump(8);g_assert(nd==9&&delivered[8]==7);
 grd_rdp_surface_renderer_update_inflight(&r,4);grd_rdp_surface_renderer_submit_buffer(&r,b+8);pump(20);g_assert(nd==9);
 r.window=(GrdRdpFrameWindow){.size=2,.n_frames=3};grd_rdp_surface_renderer_update_inflight(&r,3);g_assert(r.max_inflight==2);pump(20);g_assert(nd==9);
 grd_rdp_surface_renderer_update_inflight(&r,1);pump(5);g_assert(nd==10&&delivered[9]==8);
 g_print("PASS: adaptive window\n");
 g_print("PASS: fresh frame, last frame after pause, encode busy\n");
 g_source_destroy(r.render_source);g_source_unref(r.render_source);g_source_unref(r.frame_upgrade_source);
 g_hash_table_unref(r.registered_buffers);g_hash_table_unref(r.assigned_frame_slots);g_object_unref(r.renderer);g_object_unref(sock);close(peer);return 0;
}
'''
with tempfile.TemporaryDirectory() as tmp:
    exe=tmp+'/test'
    sp.run(['gcc','-I/work/t','-I',str(srcdir),'-o',exe,'-x','c','-',str(srcdir/'grd-rdp-frame-governor.c'),'-lm',*sp.check_output(['pkg-config','--cflags','--libs','gio-2.0'],text=True).split()],input=code,text=True,check=True)
    sys.exit(sp.run([exe],timeout=8).returncode)
