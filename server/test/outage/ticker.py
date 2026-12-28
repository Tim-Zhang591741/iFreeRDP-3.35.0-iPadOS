import gi; gi.require_version('Gtk','4.0'); from gi.repository import Gtk,GLib
def go(a):
    l=Gtk.Label(); n=[0]; w=Gtk.ApplicationWindow(application=a,child=l,decorated=False); w.fullscreen(); w.present()
    GLib.timeout_add(50, lambda: (n.__setitem__(0,n[0]+1), l.set_label('%d '%n[0]*60), True)[-1])
a=Gtk.Application(application_id='t.tick'); a.connect('activate',go); a.run()
