# 铺满屏幕的测试页：四列分别要求箭头、文字光标、手型、不显示指针；底色有渐变，便于看出叠加误差
import gi; gi.require_version('Gtk','4.0'); from gi.repository import Gtk,Gdk
def go(a):
    p=Gtk.CssProvider(); p.load_from_data(b'.a{background:#fff;}.b{background:#246;}.c{background:linear-gradient(#f80,#08f);}.d{background:#8a8;}'); Gtk.StyleContext.add_provider_for_display(Gdk.Display.get_default(),p,900)
    b=Gtk.Box(homogeneous=True); t=[0]
    def sc(c,x,y): t[0]+=y; print('滚动 %.1f'%(t[0]*120),flush=True)
    k=Gtk.EventControllerScroll(flags=Gtk.EventControllerScrollFlags.VERTICAL); k.connect('scroll',sc); b.add_controller(k)
    for c,n in zip('abcd',('default','text','pointer','none')):
        x=Gtk.Box(hexpand=True,vexpand=True); x.add_css_class(c); x.set_cursor_from_name(n); b.append(x)
    w=Gtk.ApplicationWindow(application=a,child=b,decorated=False); w.fullscreen(); w.present()
a=Gtk.Application(application_id='t.pointer'); a.connect('activate',go); a.run()
