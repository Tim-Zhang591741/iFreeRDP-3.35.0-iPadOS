"""把显卡编码源码里和显示桌面有关的两处换掉，让它不需要桌面也能运行：prepare.py 源码目录 输出文件"""
import sys
s=open(sys.argv[1]+'/grd-hwaccel-nvidia.c').read()
def one(a,b):
    global s; assert s.count(a)==1,(a,s.count(a)); s=s.replace(a,b)
one('''!get_cuda_devices_from_gl_context (hwaccel_nvidia, egl_thread,
                                         &cu_device_count, cu_devices)''','cuda_funcs->cuDeviceGet (&cu_devices[0], 0) != CUDA_SUCCESS || !(cu_device_count = 1)')
one('  run_function_in_egl_thread (hwaccel_nvidia, push_cuda_context_in_egl_thread);\n','')
open(sys.argv[2],'w').write(s+'\nvoid grd_egl_thread_add_task(void){g_assert_not_reached();}\n')
