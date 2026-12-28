# 服务端

基于 Fedora 的 gnome-remote-desktop-51.0-1.fc45，全部改动在 `gnome-remote-desktop-51.0-1.fc45.patch` 一份补丁里。

## 重建

```bash
tar xf gnome-remote-desktop-51.0.tar.xz && cd gnome-remote-desktop-51.0
patch -p1 < ../gnutls-anontls.patch
patch -p1 < ../gnome-remote-desktop-51.0-1.fc45.patch
meson setup build && ninja -C build src/gnome-remote-desktop-daemon
```

源码包和 `gnutls-anontls.patch` 都在 Fedora 的 src.rpm 里。

`test/reg.sh` 是离线回归测试，每行应为 `rc=0`。`test/encode/run.sh 旧版提交` 在显卡上比较两版编码结果，并测换编码器。`test/pointer/` 在断网的隔离桌面里启动真实的服务端并连接，`crash/run.sh` 反复连接并停用正在录制的屏幕，检查桌面会不会崩溃。`test/motion-gpu.sh` 在显卡上逐帧比较位移检测与原来的处理器版。`test/outage/all.sh iPad端源码目录` 模拟断网和失联后重连。`test/measure.py` 在主机上量真机的帧率、延迟和流量。

除 `measure.py` 外，这些测试依赖编译目录的布局（`build.sh`、`build/`、`t/`），在本机的 `ifreerdp-v7-server/server/` 里运行。

## 行为

- 编码：NVENC P4 超低延迟预设。优先 10 位 AV1，出错时依次改用 8 位 AV1、HEVC、H.264。滚动时把位移告诉编码器，并记住最近 6 张画面，切换窗口时直接引用。
- 编码器按“先建的后销毁”处理：换编码器时先销毁再新建；旧会话先结束时，它的编码器等更新的都销毁后再销毁。否则显卡驱动 620.85.02 会读已释放的内存（`test/encode/destroy-order.c` 可复现）。新编码器建不起来时断开这次连接，重连时重新选择格式。
- 位移检测和画面记忆的比较都在显卡上做，亮度图不复制到内存。显卡程序加载失败时不提示位移，画面仍然正确。
- 断网：60 秒内恢复就不断开，断网期间每秒重发一次。超过后断开，电脑随后锁屏。
- 新连接登录后，先停掉旧会话再建立自己的虚拟屏，所以同时只有一台设备连接，虚拟屏总是 `Meta-0`。
- 画质：网络空闲时固定为最高档，拥塞时先降低画质保住帧率，停下后补回。
- 发送：只编码最新的画面，按往返时间调整在途帧数，静止后网速估计偏低时重新测速。
- 帧率：两台设备在同一网络时，`grd-rate` 把虚拟屏切到 120 Hz，否则 60 Hz。
- 指针：客户端支持时由它绘制，只用于单独在用的虚拟屏 `Meta-0`。
- `GRD_RDP_AVC_KERNEL` 是颜色转换程序 `avc.ptx` 的位置，没有时用系统自带的，那时没有 10 位。
- 测量：建立 `$XDG_RUNTIME_DIR/grd-v3-trace` 后，日志里每帧写一行。

`src/channel-pdu-tracker.c` 绕开 FreeRDP 3.34.2 的一个缺陷，系统升级到带修复的版本后可以删除。
