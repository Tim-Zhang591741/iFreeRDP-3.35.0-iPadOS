#include <freerdp/client/disp.h>
#include <freerdp/channels/disp.h>
/* 测试用的 RDP 连接端：像 iPad 一样收画面和指针图像，按脚本移动指针，把画面和指针存成文件。
 * 用法：rdp 端口 颜色指针缓存大小 宽 高 输出目录 < 命令
 * 命令：m x y 移动；w 毫秒 等待；s 名字 存画面和指针；d/u 左键按下/松开 */
#include <freerdp/freerdp.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <linux/sockios.h>
/* Linux 上用 SIOCOUTQ 代替苹果的 SO_NWRITE，其余与 iPad 编译的是同一份文件 */
#define SO_NWRITE (-77)
static int gso(int f, int l, int o, void *v, socklen_t *n) { return o == SO_NWRITE ? ioctl(f, SIOCOUTQ, v) : getsockopt(f, l, o, v, n); }
#define getsockopt gso
#include "ios_outage.c"
#undef getsockopt
static OutageWatch watch; static int health; static void stamp(const char *t) { struct timespec q; clock_gettime(CLOCK_REALTIME, &q); struct tm m; localtime_r(&q.tv_sec, &m); printf("%s %02d:%02d:%02d.%03ld\n", t, m.tm_hour, m.tm_min, m.tm_sec, q.tv_nsec / 1000000); fflush(stdout); }
static BOOL on_ping(rdpAutoDetect *a, RDP_TRANSPORT_TYPE t, UINT16 type, UINT16 n) { outage_watch_ping(&watch); return TRUE; }
#include <freerdp/client.h>
#include <freerdp/client/channels.h>
#include <freerdp/client/cmdline.h>
#include <freerdp/gdi/gdi.h>
#include <freerdp/gdi/gfx.h>
#include <freerdp/channels/channels.h>
#include <freerdp/graphics.h>
#include <freerdp/codec/color.h>
#include <winpr/sysinfo.h>
#include <winpr/string.h>
#include <winpr/synch.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include <stdlib.h>
#include <fcntl.h>
typedef struct { rdpPointer p; BYTE *rgba; } Ptr;
static const char *out; static int frames, sets, news, nulls, defaults; static double pixels;
static struct { int w, h, hx, hy, shown; BYTE *rgba; } cur;
static BOOL p_new(rdpContext *c, rdpPointer *p) { Ptr *x = (Ptr *)p; news++;
  x->rgba = calloc(4, p->width * p->height);
  return freerdp_image_copy_from_pointer_data(x->rgba, PIXEL_FORMAT_RGBA32, 0, 0, 0, p->width, p->height, p->xorMaskData, p->lengthXorMask, p->andMaskData, p->lengthAndMask, p->xorBpp, &c->gdi->palette); }
static void p_free(rdpContext *c, rdpPointer *p) { Ptr *x = (Ptr *)p; if (cur.rgba == x->rgba) cur.rgba = NULL; free(x->rgba); x->rgba = NULL; }
static BOOL p_set(rdpContext *c, rdpPointer *p) { sets++; cur.w = p->width; cur.h = p->height; cur.hx = p->xPos; cur.hy = p->yPos; cur.rgba = ((Ptr *)p)->rgba; cur.shown = 1; return TRUE; }
static BOOL p_null(rdpContext *c) { nulls++; cur.shown = 0; return TRUE; }
static BOOL p_default(rdpContext *c) { defaults++; cur.shown = 2; return TRUE; }
static int npos, px = -1, py = -1; static BOOL p_pos(rdpContext *c, UINT32 x, UINT32 y) { npos++; px = x; py = y; if (getenv("LOGPOS")) printf("  位置 %u,%u\n", x, y); return TRUE; }
static BOOL end_paint(rdpContext *c) { HGDI_RGN r = c->gdi->primary->hdc->hwnd->invalid; if (!r->null) { static UINT64 last; UINT64 n = GetTickCount64(); if (last && n - last > 300) { struct timespec q; clock_gettime(CLOCK_REALTIME, &q); struct tm m; localtime_r(&q.tv_sec, &m); printf("停顿 %llu ms，恢复于 %02d:%02d:%02d.%03ld\n", (unsigned long long)(n - last), m.tm_hour, m.tm_min, m.tm_sec, q.tv_nsec / 1000000); fflush(stdout); } last = n; frames++; pixels += (double)r->w * r->h; } c->gdi->primary->hdc->hwnd->invalid->null = TRUE; c->gdi->primary->hdc->hwnd->ninvalid = 0; return TRUE; }
static BOOL resize(rdpContext *c) {  printf("  桌面大小 %u×%u\n", freerdp_settings_get_uint32(c->settings, FreeRDP_DesktopWidth), freerdp_settings_get_uint32(c->settings, FreeRDP_DesktopHeight)); return gdi_resize(c->gdi, freerdp_settings_get_uint32(c->settings, FreeRDP_DesktopWidth), freerdp_settings_get_uint32(c->settings, FreeRDP_DesktopHeight)); }
static BOOL post(freerdp *i) { if (!gdi_init(i, PIXEL_FORMAT_BGRX32)) return FALSE;
  rdpPointer p = { .size = sizeof(Ptr), .New = p_new, .Free = p_free, .Set = p_set, .SetNull = p_null, .SetDefault = p_default, .SetPosition = p_pos };
  graphics_register_pointer(i->context->graphics, &p); i->context->update->EndPaint = end_paint; i->context->update->DesktopResize = resize; return TRUE; }
static DispClientContext *disp; static void on_ch(void *c, const ChannelConnectedEventArgs *e) { if (!strcmp(e->name, DISP_DVC_CHANNEL_NAME)) disp = (DispClientContext *)e->pInterface; }
static BOOL pre(freerdp *i) { PubSub_SubscribeChannelConnected(i->context->pubSub, on_ch); PubSub_SubscribeChannelConnected(i->context->pubSub, freerdp_client_OnChannelConnectedEventHandler); PubSub_SubscribeChannelDisconnected(i->context->pubSub, freerdp_client_OnChannelDisconnectedEventHandler); return TRUE; }
static BOOL loadch(freerdp *i) { return freerdp_client_load_channels(i); }
static DWORD cert(freerdp *i, const char *h, UINT16 port, const char *a, const char *b, const char *c, const char *d, DWORD f) { return 1; }
static void save(rdpContext *c, const char *n) { char f[300]; rdpGdi *g = c->gdi; snprintf(f, sizeof f, "%s/%s.ppm", out, n); FILE *o = fopen(f, "wb"); fprintf(o, "P6\n%d %d\n255\n", g->width, g->height);
  for (int y = 0; y < g->height; y++) for (int x = 0; x < g->width; x++) { BYTE *b = g->primary_buffer + y * g->stride + x * 4; fputc(b[2], o); fputc(b[1], o); fputc(b[0], o); } fclose(o);
  snprintf(f, sizeof f, "%s/%s.cur", out, n); o = fopen(f, "wb"); fprintf(o, "%d %d %d %d %d\n", cur.shown, cur.w, cur.h, cur.hx, cur.hy); if (cur.rgba) fwrite(cur.rgba, 4, cur.w * cur.h, o); fclose(o);
  printf("%s 帧=%d 像素=%.0f 新图=%d 设置=%d 隐藏=%d 默认=%d 显示=%d 大小=%dx%d 热点=%d,%d 位置消息=%d 最后=%d,%d\n", n, frames, pixels, news, sets, nulls, defaults, cur.shown, cur.w, cur.h, cur.hx, cur.hy, npos, px, py); fflush(stdout); }
static BOOL pump(rdpContext *c, UINT64 until) { do { HANDLE h[64]; DWORD n = freerdp_get_event_handles(c, h, 64); INT64 left = (INT64)until - (INT64)GetTickCount64(); WaitForMultipleObjects(n, h, FALSE, left > 0 ? (left > 5 ? 5 : left) : 0); if (!freerdp_check_event_handles(c)) return FALSE;
  if (getenv("WATCH")) { int s = outage_watch_check(&watch, c, h, n); if (s != health) stamp(s == 0 ? "判断：恢复" : s == 1 ? "判断：断网" : "判断：重连"); health = s;
    if (s == CONNECTION_LOST) { if (!freerdp_reconnect(c->instance)) return FALSE; outage_watch_start(&watch); health = 0; stamp("已重连"); } } } while (GetTickCount64() < until); return TRUE; }
int main(int a, char **v) { out = v[5]; RDP_CLIENT_ENTRY_POINTS e = { .Version = RDP_CLIENT_INTERFACE_VERSION, .Size = sizeof e, .ContextSize = sizeof(rdpClientContext) };
  rdpContext *c = freerdp_client_context_new(&e); rdpSettings *s = c->settings; freerdp *i = c->instance;
  i->PreConnect = pre; i->PostConnect = post; i->LoadChannels = loadch; i->VerifyCertificateEx = cert;
  freerdp_settings_set_string(s, FreeRDP_ServerHostname, "127.0.0.1"); freerdp_settings_set_uint32(s, FreeRDP_ServerPort, atoi(v[1]));
  freerdp_settings_set_string(s, FreeRDP_Username, "TestU"); freerdp_settings_set_string(s, FreeRDP_Password, "TestPw"); freerdp_settings_set_bool(s, FreeRDP_IgnoreCertificate, TRUE);
  freerdp_settings_set_uint32(s, FreeRDP_ColorPointerCacheSize, atoi(v[2])); freerdp_settings_set_uint32(s, FreeRDP_DesktopWidth, atoi(v[3])); freerdp_settings_set_uint32(s, FreeRDP_DesktopHeight, atoi(v[4]));
  if (getenv("SCALE")) { freerdp_settings_set_uint32(s, FreeRDP_DesktopScaleFactor, atoi(getenv("SCALE"))); freerdp_settings_set_uint32(s, FreeRDP_DeviceScaleFactor, 100); freerdp_settings_set_uint32(s, FreeRDP_DesktopPhysicalWidth, 262); freerdp_settings_set_uint32(s, FreeRDP_DesktopPhysicalHeight, 197); }
  freerdp_settings_set_uint32(s, FreeRDP_ColorDepth, 32); freerdp_settings_set_bool(s, FreeRDP_SupportGraphicsPipeline, TRUE); freerdp_settings_set_bool(s, FreeRDP_RemoteFxCodec, TRUE); freerdp_settings_set_bool(s, FreeRDP_NetworkAutoDetect, TRUE); freerdp_settings_set_bool(s, FreeRDP_SupportDisplayControl, getenv("DISP") != NULL); freerdp_settings_set_bool(s, FreeRDP_MultiTouchInput, TRUE);
  freerdp_settings_set_bool(s, FreeRDP_RedirectClipboard, FALSE);
  if (getenv("KA")) { freerdp_settings_set_uint32(s, FreeRDP_TcpKeepAliveRetries, 28); freerdp_settings_set_uint32(s, FreeRDP_TcpAckTimeout, 90000); } /* 像 iPad：没有确认超时，也没有重传间隔上限 */
  c->autodetect->RequestReceived = on_ping; outage_watch_start(&watch);
  UINT64 t0 = GetTickCount64();
  if (!freerdp_connect(i)) { printf("连不上 %08x\n", freerdp_get_last_error(c)); return 2; }
  UINT64 t1 = GetTickCount64(); while (!frames && GetTickCount64() < t1 + 15000) if (!pump(c, GetTickCount64() + 2)) break;
  printf("连接 %llu ms，第一张画面 %llu ms\n", (unsigned long long)(t1 - t0), (unsigned long long)(GetTickCount64() - t0)); fflush(stdout);
  char l[200], n[100]; int x, y; while (fgets(l, sizeof l, stdin)) { BOOL ok = TRUE;
    if (sscanf(l, "m %d %d", &x, &y) == 2) { freerdp_input_send_mouse_event(c->input, PTR_FLAGS_MOVE, x, y); ok = pump(c, GetTickCount64() + 8); }
    else if (sscanf(l, "w %d", &x) == 1) ok = pump(c, GetTickCount64() + x);
    else if (sscanf(l, "s %99s", n) == 1) save(c, n);
    else if (*l == 'd' || *l == 'u') { freerdp_input_send_mouse_event(c->input, PTR_FLAGS_BUTTON1 | (*l == 'd' ? PTR_FLAGS_DOWN : 0), x, y); ok = pump(c, GetTickCount64() + 8); }
    else if (sscanf(l, "t %d %d", &x, &y) == 2) { rdpClientContext *k = (rdpClientContext *)c; freerdp_client_handle_touch(k, FREERDP_TOUCH_DOWN, 1, 0, x, y); pump(c, GetTickCount64() + 60); freerdp_client_handle_touch(k, FREERDP_TOUCH_UP, 1, 0, x, y); ok = pump(c, GetTickCount64() + 60); }
    else if (sscanf(l, "v %d %d", &x, &y) == 2) { for (int k = 0; k < y; k++) { freerdp_input_send_mouse_event(c->input, PTR_FLAGS_WHEEL | (x & 0x1FF), 0, 0); ok = pump(c, GetTickCount64() + 4); } }
    else if (sscanf(l, "r %d %d", &x, &y) == 2) { DISPLAY_CONTROL_MONITOR_LAYOUT q = { .Flags = DISPLAY_CONTROL_MONITOR_PRIMARY, .Width = x, .Height = y, .PhysicalWidth = 262, .PhysicalHeight = 197, .DesktopScaleFactor = getenv("SCALE") ? atoi(getenv("SCALE")) : 100, .DeviceScaleFactor = 100 }; if (disp) disp->SendMonitorLayout(disp, 1, &q); else printf("没有 disp 通道\n"); ok = pump(c, GetTickCount64() + 1500); }
    else if (sscanf(l, "k %99s", n) == 1) { WCHAR *q = ConvertUtf8ToWCharAlloc(n, NULL); for (WCHAR *z = q; *z; z++) { freerdp_input_send_unicode_keyboard_event(c->input, 0, *z); freerdp_input_send_unicode_keyboard_event(c->input, KBD_FLAGS_RELEASE, *z); } free(q); ok = pump(c, GetTickCount64() + 50); }
    else if (*l == '!') { system(l + 1); ok = pump(c, GetTickCount64() + 1); }
    if (!ok) { printf("断线 %08x\n", freerdp_get_last_error(c)); return 3; } }
  freerdp_disconnect(i); return 0; }
