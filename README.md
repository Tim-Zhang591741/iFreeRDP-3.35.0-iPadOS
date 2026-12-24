# FreeRDP master 四补丁测试

只用于编译和真机测试准备提交给 FreeRDP 的四个补丁，不合并到 main。

- `patches/1-*` 到 `4-*`：各个补丁；`all-four.diff`：合并版；`build-fixes.diff`：只为在构建机上编译，不提交给 FreeRDP。
- `ifreerdp-3.35.0-ipados-h264-2752x2064.patch`：从 3.35.0 到上述 master 加合并版和构建修正的全部差异，构建流程读取它。
- 应用名为 “iFreeRDP Test”，与正式应用并存。
