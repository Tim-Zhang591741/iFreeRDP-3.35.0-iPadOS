"""Compile the actual layout functions with recording stand-ins for Mutter and RDP."""
from pathlib import Path
import subprocess, sys, tempfile
s=Path(sys.argv[1]).read_text()
def function(name):
    start=s.index('\n'+name+' (')+1
    return s[start:s.index('\n}',start)+2]
assert '#define LOCAL_CURSOR_MONITOR "Meta-0"' in s
c='''
#include <stdint.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct { int settings; } rdpContext;
typedef int GrdRdpCursorRenderer,gboolean,GrdContext,GrdSettings,GrdSession,GrdRdpScreenShareMode,GrdScreenCastCursorMode;
typedef struct { int session_started; int *session_rdp; void *layout_update_source,*pending_streams,*pending_video_sizes; } GrdRdpLayoutManager;
typedef struct { GrdRdpLayoutManager *layout_manager; void *virtual_monitor; const char *connector; } SurfaceContext;
enum { GRD_RDP_SCREEN_SHARE_MODE_MIRROR_PRIMARY, GRD_RDP_SCREEN_SHARE_MODE_EXTEND };
enum { GRD_SCREEN_CAST_CURSOR_MODE_EMBEDDED=1, GRD_SCREEN_CAST_CURSOR_MODE_METADATA=2 };
static int user,mode,cache,hidden,captured,synced;
static const char *active,*recorded;
static rdpContext rdp;
#define TRUE 1
#define GRD_SESSION(x) (x)
#define grd_session_get_context(x) (x)
#define grd_context_get_settings(x) (x)
#define GRD_IS_SETTINGS_USER(x) (*(x))
#define grd_session_rdp_get_screen_share_mode(x) mode
#define g_source_set_ready_time(...)
#define g_hash_table_add(...)
#define g_assert assert
#define g_message(...)
#define LOCAL_CURSOR_MONITOR "Meta-0"
#define grd_session_rdp_get_rdp_context(x) (&rdp)
#define freerdp_settings_get_uint32(x,y) cache
#define LOCAL_CURSOR_COLOR_CACHE_SIZE 17
#define grd_session_rdp_get_cursor_renderer(x) (x)
#define grd_rdp_cursor_renderer_enable_position_sync(x) (synced++)
#define hide_default_cursor(x) (hidden++)
#define grd_session_record_virtual(a,b,c,d) (captured=(c))
#define grd_session_record_monitor(a,b,c,d) (recorded=(c),captured=(d))
#define is_only_active_monitor(x) (!strcmp(x,active))
static gboolean
'''+function('does_client_draw_cursor')+'\nstatic gboolean\n'+function('should_embed_cursor')+'\nvoid\n'+function('grd_rdp_layout_manager_notify_session_started')+'\nstatic void\n'+function('create_stream')+'''
int main(void){
  GrdRdpLayoutManager lm={.session_rdp=&user};
  const char *connectors[]={NULL,"eDP-1","Meta-0"};
  for(user=0;user<=1;user++)for(cache=17;cache<=20;cache+=3)for(int c=0;c<3;c++){
    SurfaceContext ctx={&lm,c?NULL:&lm,c?"":NULL};
    active=connectors[c]; recorded=NULL;
    /* Only that monitor and virtual monitors of the session */
    int local=cache==17&&c!=1, embed=user&&!local;
    mode=c?GRD_RDP_SCREEN_SHARE_MODE_MIRROR_PRIMARY:GRD_RDP_SCREEN_SHARE_MODE_EXTEND;
    hidden=captured=synced=0;
    grd_rdp_layout_manager_notify_session_started(&lm);
    create_stream(&ctx,1);
    printf("user=%d cache=%d monitor=%s hidden=%d cursor-mode=%d\\n",user,cache,connectors[c]?connectors[c]:"-",hidden,captured);
    if(hidden!=embed || captured!=(embed?1:2) || synced!=local || (c&&strcmp(recorded,local?"Meta-0":"")))return 1;
  }
}
'''
with tempfile.TemporaryDirectory() as d:
    test=Path(d)/'test'
    subprocess.run(['cc','-x','c','-','-o',test],input=c,text=True,check=True)
    sys.exit(subprocess.run([test]).returncode)
