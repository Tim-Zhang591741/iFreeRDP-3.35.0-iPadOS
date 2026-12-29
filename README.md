# FreeRDP master 画面直接显示测试

只用于编译和真机测试准备提交给 FreeRDP 的补丁，不合并到 main。

- `patches/ios-direct-picture/`：准备提交的 5 个提交；`ios-direct-picture.diff` 是合并版。
- `patches/test-only.diff`：只在测试应用里的改动，不提交：编进 AV1（dav1d）、[清晰度修正](https://github.com/FreeRDP/FreeRDP/pull/14773)、AV1 能力声明修正（并声明 HEVC，服务端要求）、高度取 64 的倍数、构建修正、屏幕左上角的数据，以及每 10 秒在直接显示和转换之间切换。
- `ifreerdp-3.35.0-ipados-h264-2752x2064.patch`：从 3.35.0 到测试应用的全部差异，构建流程读取它。
- 应用名为 “iFreeRDP Test”，与正式应用并存。

性能设置里打开 H.264 时用 H.264（AVC420），关闭 H.264、打开 GFX 时用 AV1。
