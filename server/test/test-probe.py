"""抽取真实的取样和重新测速函数，在本机内核上核对：BBR 会重新开始测速，其他算法不受影响。
用法: test-probe.py 源码目录 [输出.so]    给出第二个参数时只编译成库，供模拟线路用"""
import socket,subprocess as sp,sys,tempfile,time,ctypes as C
d=sys.argv[1];src=open(d+'/grd-rdp-surface-renderer.c').read()
def fn(n):
    k=src.index('\n'+n+' (');return src[src.rfind('\n',0,k)+1:src.index('\n}\n',k)+3]
gain=src[src.index('#define PROBING_PACING_GAIN'):];gain=gain[:gain.index('\n')+1]
code=r"""
#include <gio/gio.h>
#include <errno.h>
#include <string.h>
#include <linux/inet_diag.h>
#include <linux/sockios.h>
#include <linux/tcp.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include "grd-rdp-frame-governor.h"
typedef void GrdSessionRdp;
typedef struct {struct{gint enabled;}trace;struct{GrdRdpFrameGovernor governor;}flow;} GrdRdpSurface;
typedef struct {GrdRdpSurface*rdp_surface;void*renderer;gint transfer_rate;gboolean can_probe_link;} GrdRdpSurfaceRenderer;
static int the_fd,disabled,probes;
#define grd_rdp_renderer_get_session(r) (r)
#define grd_session_rdp_get_socket_connection(s) ((void)(s),(GSocketConnection*)1)
#define g_socket_connection_get_socket(c) (c)
#define g_socket_get_fd(s) ((void)(s),the_fd)
#define runtime_file_exists(n) (strcmp(n,"grd-v63-no-probe")?-1:disabled)
#undef g_message
#define g_message(...) (probes++)
"""+gain+''.join(fn(n) for n in('sample_congestion_control','set_congestion_control','probe_link','sample_link'))+r"""
static GrdRdpSurface S={.trace.enabled=1};static GrdRdpSurfaceRenderer R={.rdp_surface=&S,.can_probe_link=TRUE};
/* 返回：1 可以发，2 刚触发 */
int step(int fd,int off,double*out){GrdRdpLinkSample s={};int r=0,b=probes;the_fd=fd;disabled=off;g_assert(sample_link(&R,&s));if(grd_rdp_frame_governor_needs_probe(&S.flow.governor,&s))probe_link(&R,&s);r=grd_rdp_frame_governor_has_room(&S.flow.governor,&s,FALSE);out[0]=s.assumed_rate/1e3;out[1]=S.flow.governor.delivery_capacity/1e3;out[2]=s.is_probing;out[3]=s.queued_bytes;return r|(probes>b)<<1;}
void probe(int fd){GrdRdpLinkSample s={};the_fd=fd;disabled=0;probe_link(&R,&s);g_assert(R.can_probe_link);}
"""
out=sys.argv[2] if len(sys.argv)>2 else tempfile.mkdtemp()+'/p.so'
sp.run(['gcc','-O2','-shared','-fPIC','-I/work/t','-I'+d,'-Wall','-Werror','-Wno-unused-value','-o',out,'-x','c','-',d+'/grd-rdp-frame-governor.c','-lm',*sp.check_output(['pkg-config','--cflags','--libs','gio-2.0'],text=True).split()],input=code,text=True,check=True)
if len(sys.argv)>2:sys.exit()
L=C.CDLL(out);buf=(C.c_double*4)();l=socket.create_server(('127.0.0.1',0))
def conn(cc):
    s=socket.create_connection(l.getsockname());s.setsockopt(6,socket.TCP_CONGESTION,cc);return s,l.accept()[0]
name=lambda s:s.getsockopt(6,socket.TCP_CONGESTION,16).split(b'\0')[0]
s,p=conn(b'bbr');data=b'x'*200000
# 限速 20 MB/s 并持续发送，让 BBR 测到上限、离开快速探测阶段
import threading
s.setsockopt(socket.SOL_SOCKET,47,20000000);got=[0]
def reader():
    while got[0]<20000000:got[0]+=len(p.recv(1<<20))
t=threading.Thread(target=reader);t.start();s.sendall(b'x'*20000000);t.join();L.step(s.fileno(),0,buf);a=list(buf);assert a[0]>1000 and not a[2],a
L.probe(s.fileno());assert name(s)==b'bbr';s.sendall(b'x');p.recv(1);time.sleep(.1);L.step(s.fileno(),0,buf);b=list(buf);assert b[2]==1,(a,b)
s.sendall(data);assert len(p.recv(200000,socket.MSG_WAITALL))==200000;print('PASS: 重新测速后仍是 BBR，回到快速探测阶段，数据不受影响')
s,p=conn(b'cubic');s.sendall(data);L.step(s.fileno(),0,buf);assert buf[0]==0 and name(s)==b'cubic';print('PASS: 其他算法不报告速度，不会触发')
