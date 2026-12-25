# iFreeRDP 交接与下一步优化

更新于 2026-12-25。**当前版本为已装机的 iPad V6.1 和 Fedora 用户级 grd-v61 服务（V6.1）。** 服务端回滚点依次为 grd-v6、grd-v52、grd-v51、grd-v5、grd-v4 或 grd-v41、grd-v35、grd-v3 和 grd-flow，客户端回滚点为 V6、V5.2、V4 和 V2。各版的行为见下文“版本概要”，V4 及更早的对照数据在后面各节。

## 从哪里继续

| 版本 | 代码和构建 | 用途 |
|---|---|---|
| V6.1 | [4f328cb](https://github.com/Tim-Zhang591741/iFreeRDP-3.35.0-iPadOS/commit/4f328cb9c383fed2983596b5469b39f888e84467) · [成功构建](https://github.com/Tim-Zhang591741/iFreeRDP-3.35.0-iPadOS/actions/runs/51715995903) | 当前安装版，分支 `build/ipados-v61` |
| V6 | [e3698e5](https://github.com/Tim-Zhang591741/iFreeRDP-3.35.0-iPadOS/commit/e3698e5b23eb3f61e6e44d28ad76af96f47f674b) · [成功构建](https://github.com/Tim-Zhang591741/iFreeRDP-3.35.0-iPadOS/actions/runs/51535380984) | 客户端回滚点，分支 `build/ipados-v6` |
| V5.2 | [34cc00f](https://github.com/Tim-Zhang591741/iFreeRDP-3.35.0-iPadOS/commit/34cc00f248afff5eb7ac67d7befa5dd860d769a4) · [成功构建](https://github.com/Tim-Zhang591741/iFreeRDP-3.35.0-iPadOS/actions/runs/51504410645) | 客户端回滚点，分支 `build/ipados-v52` |
| V4 | [d07ae90](https://github.com/Tim-Zhang591741/iFreeRDP-3.35.0-iPadOS/commit/d07ae904e7ef4bf242d6b9a6805aa94f69d7e687) · [成功构建](https://github.com/Tim-Zhang591741/iFreeRDP-3.35.0-iPadOS/actions/runs/51297702717) | 客户端回滚点，分支 `build/ipados-v4-hevc` |
| V2 | [2e8e9de](https://github.com/Tim-Zhang591741/iFreeRDP-3.35.0-iPadOS/commit/2e8e9def0b6880225e54f5235ed18832ae4bfe1e) · [成功构建](https://github.com/Tim-Zhang591741/iFreeRDP-3.35.0-iPadOS/actions/runs/51228423801) | 客户端回滚点，分支 `build/ipados-v2-resume` |
| 原生触控 V1 | [771d57a](https://github.com/Tim-Zhang591741/iFreeRDP-3.35.0-iPadOS/commit/771d57adf816e959ee85a714eefc7b83b80d8247) · [成功构建](https://github.com/Tim-Zhang591741/iFreeRDP-3.35.0-iPadOS/actions/runs/51219741869) | 更早的客户端回滚点，分支 `build/ipados-native-touch` |
| 早期 H.264 版 | [bd273cb](https://github.com/Tim-Zhang591741/iFreeRDP-3.35.0-iPadOS/commit/bd273cb42742237b08696c64ec5f48d66dc02854) · [成功构建](https://github.com/Tim-Zhang591741/iFreeRDP-3.35.0-iPadOS/actions/runs/51022534963) | 09:20 的网络对照样本，尚未加入 RDPEI |

- 仓库存放构建脚本和累计补丁。在上述 V6.1 提交基础上新开分支，避免从默认分支丢失定制改动。修改前先查 GitHub 上游和已有实现。
- [工作流](.github/workflows/build-ipados-ipa.yml) 拉取 [FreeRDP 3.35.0](https://github.com/FreeRDP/FreeRDP/tree/61927fa6a2a2176434cf9135bb70a0081da05e48)，应用 [累计补丁](patches/ifreerdp-3.35.0-ipados-h264-2752x2064.patch)，使用 Xcode 编译 ARM64，再由 [打包脚本](scripts/package_and_verify_ipa.sh) 检查并生成 SideStore IPA。修改后从干净上游重新执行 git apply --check 和实际应用，确认无遗漏。推送到 build/** 将触发构建，只改文档时在提交信息中加 `[skip ci]`。
- 原始 IPA 的 SHA-256：V4 为 `dfe12a174444d7b8995f543cd4ba840e9e60099947a9caa86b42aa2e487dd2cf`，V2 为 `4b9bbd695e887366611ae387f4b584541db4742e8731150bd9129d474579fa91`。校验对象为 SideStore 重签名前的 IPA。Actions 产物保留 30 天，过期可按固定提交重建。各版应用标识相同，回退时直接覆盖安装旧版，不要先删除应用，以保留书签和连接配置。签名时若下载描述文件超时，换网络重试即可，与 IPA 无关。

## 现有功能及代码位置

保留 2752×2064 原生分辨率、60 Hz 虚拟桌面、H.264、H.265 和 AV1 硬件解码、麦克风、单鼠标、原生触控、妙控键盘和触控板、剪贴板、三指工具栏及 Stats。iPad 本地调度最高 120 Hz，实际远端帧率需另测。单鼠标依赖服务端把光标嵌入视频，连其他服务器可能看不到箭头。

以下路径均相对于应用补丁后的 FreeRDP 源码。

| 文件 | 已实现与注意事项 |
|---|---|
| `client/iOS/Views/RDPSessionView.m` | 手指走 RDPEI，最多同时转发两指，三指预留工具栏。合并待更新区域，每个纹理限制一个 GPU 读取任务。暂时拿不到 drawable 时保留更新并重试，回前台重建纹理并整屏重绘。 |
| `client/iOS/Controllers/RDPSessionViewController.m` | 处理 App 和 Scene 前后台事件、触点取消、触控板滚轮和 Stats。RDPEI 不可用时用原鼠标手势。 |
| `client/iOS/FreeRDP/ios_freerdp_events.m` | 定长输入记录和 WinPR 事件唤醒，每批最多 32 条。合并连续移动，保留按下、释放、取消和键盘边界。后台通过 FreeRDP 的 gdi_send_suppress_output 暂停输出。 |
| `client/iOS/FreeRDP/ios_freerdp.m` | 保留原 DecodeResult 统计。跨后台恢复时，首张成功画面前检测到两次 AVC 解码失败，可尝试一次重连。普通网络断线另有自动重连路径。 |
| `libfreerdp/codec/h264_videotoolbox.m`、`libfreerdp/gdi/gfx.c` | VideoToolbox 解码 H.264 和 H.265，画面以 `CVPixelBuffer` 经 `RdpgfxClientContext::VideoPicture` 交给界面绘制。其他指令需要帧缓冲时才在 CPU 上转换。 |
| `client/iOS/Models/RDPSession.m`、`FreeRDP/ios_freerdp_ui.m` | 跨线程合并更新，显示 RTT、带宽使用、解码耗时、输入队列及恢复次数。 |

可参考 [FreeRDP SDL 的输出暂停和恢复](https://github.com/FreeRDP/FreeRDP/blob/3.35.0/client/SDL/SDL2/sdl_disp.cpp)、[官方 RDPEI](https://github.com/FreeRDP/FreeRDP/blob/3.35.0/channels/rdpei/client/rdpei_main.c) 和 [Moonlight iOS 显示调度](https://github.com/moonlight-stream/moonlight-ios/blob/master/Limelight/Stream/VideoDecoderRenderer.m)。不要随意丢弃未解码的 H.264 参考帧。优先在编码前合并更新，或解码后跳过中间显示。

## 验证结果与证据边界

- V2 通过干净源码补丁检查、Xcode 构建、IPA 完整性和校验值检查。模拟首次 drawable 不可用且无新画面时，旧版停止刷新，V2 第二次尝试成功。模拟积压 30,000 次移动，合并 29,997 次，两个触点最终坐标及点击和按键顺序保留。该合并率仅适用于压力测试。
- 真机通过 Tailscale 直连。服务端确认 GNOME 进程使用 NVENC H.264，三轮中编码器占用峰值 14%。客户端声明 AVC420 和 AVC444，当前 GNOME NVIDIA 源码路径使用 AVC420。需要 Stats 确认当次实际编解码器及 VideoToolbox。未获得 V2 的 Stats 截图，无法从主机确认 Metal 帧率、显示耗时、合并次数、重试和 video resets。
- Fedora 测试窗口收到 38 次触摸开始和 38 次结束、525 次移动、最多两指、15 对鼠标按下及释放、41 次滚轮事件，最终无残留触点。重连后仍能收到双指输入。
- 用户确认两次后台返回均恢复且无需解锁。较短一次保持原连接。较长一次约 30 秒没有新增下行确认数据，随后服务端记录传输断开，约 0.8 秒后新连接完成图形和触控协商。尚无法确定是网络恢复还是解码保护触发。此间隔不代表首帧显示时间，也未证明完整 60 秒后台保活。尚待验证长时间后台、旋转、弱网及多轮切换。日志偶见 PipeWire 线程上下文和动态通道未就绪警告，因果未确认。

### 同一滚动脚本各三轮

| 指标 | 早期 H.264 版 | V2 |
|---|---:|---:|
| 每轮下行，十进制 KB | 218.3 / 237.7 / 129.0 | 85.4 / 81.6 / 331.5 |
| 平均上下行合计，KB | 217.0 | 178.7 |
| Ping 中位 / P95 / 峰值，ms | 29.1 / 37.6 / 51.9 | 31.6 / 49.3 / 126.0 |
| TCP 平滑 RTT 中位，ms | 30.6 | 32.8 |
| Send-Q 峰值，KB | 24.6 | 30.7 |
| 测试段重传，字节 | 0 | 0 |

统计区间从约 0.6 秒的大范围文字滚动开始至窗口关闭，包含停手后的更新和其他桌面流量。流量采用 TCP 已确认下行及收到的上行字节，不含全部隧道开销。网络样本按版本合并。原生触控 V1 缺少同脚本 TCP 日志。旧版与 V2 采样时段、网络和用户输入不同，均值差异不能归因于客户端优化。RTT 也无法衡量端到端触控显示时延。

另一次 V2 手动测试中 TCP 平滑 RTT 峰值约 199 ms，Send-Q 峰值约 650 KB，未发送量独立峰值约 361 KB。峰值队列约 435 ms 后回到 10 KB 以下。手动测试包含重连和其他桌面活动，不并入三轮对照。

## Fedora 端与回滚

测试时为 Fedora 45，系统 RPM 为 gnome-remote-desktop 51.0-1.fc45 和 freerdp-libs 3.34.2-1.fc45。实际运行用户级定制构建。先核实版本、进程、活动连接和备用入口。保留已有光标内嵌、实体屏隐私保护、断开锁屏、网络与 VPN 设置。不要强制重启正在承载远程连接的服务。

```bash
rpm -q gnome-remote-desktop freerdp-libs
unit=gnome-remote-desktop.service
readlink "/proc/$(systemctl --user show -p MainPID --value "$unit")/exe"
ss -tin 'sport = :3389'
gdctl show
journalctl --user -b -u "$unit" --no-pager | grep -E 'RDP.Flow|NVENC|embedded cursor|CapsAdvertise|RDP.INPUT' | tail
```

- 当前目录为 `~/.local/libexec/grd-v61/`，服务覆盖文件为 `~/.config/systemd/user/gnome-remote-desktop.service.d/99-v61.conf`。
- 启动时检查 RPM 版本和候选程序，不通过就交给上一版的启动脚本。异常退出会写入 `disabled` 标记，下次启动使用上一版。因此不要删除 `~/.local/libexec/` 下的 `grd-v61/`、`grd-v6/`、`grd-v52/`、`grd-v51/`、`grd-v5/`、`grd-v41/`、`grd-v4/`、`grd-v35/`、`grd-v3/`、`grd-flow/`，以及对应的 `99-v61.conf`、`99-v6.conf`、`99-v52.conf`、`99-v51.conf`、`99-v5.conf`、`99-v41.conf`、`98-v4.conf`、`97-v35.conf`、`96-v3.conf` 和 `95-flow.conf`。系统升级 gnome-remote-desktop 或 freerdp-libs 后这些版本会自动停用，需按新版本重建。
- V5 起每版在 `~/Documents/Claude/ifreerdp-<版本>/` 下有 `<版本>-step.sh`（安装、检查和测量）、`<版本>-back.sh`（回到上一版）、`deploy/` 和 `source/`（补丁、说明和测试）。逐版回退：先运行当前版的 back 脚本，再断开 iPad 约 15 秒。
- 从 V4 回到 V3.5：运行 `~/Documents/Claude/ifreerdp-v4/v4-back.sh` 或 `~/.local/libexec/grd-v4/rollback`，再断开 iPad 约 15 秒。iPad 应用不用更换，连接 V3.5 时使用 H.264。
- 从 V3.5 回到 V3：先按上一条回到 V3.5，再运行 `~/Documents/Claude/ifreerdp-v3.5/v35-back.sh` 或 `~/.local/libexec/grd-v35/rollback`，再断开 iPad 约 15 秒。
- 从 V3 回到 grd-flow：先按上一条回到 V3，再运行 `~/Documents/Claude/ifreerdp-v3/v3-back.sh` 或 `~/.local/libexec/grd-v3/rollback`，再断开 iPad 约 15 秒。切换只在连接断开后进行。`~/.local/libexec/grd-flow/rollback` 会回退到更早的 grd-embedded 版本。
- grd-flow 的二进制、配置和脚本已备份到 `~/.local/share/grd-flow-backups/20261223-141909/`，其中 `restore.sh` 默认只做检查，加 `--apply` 才会恢复并重启服务，有活动连接时拒绝执行。grd-flow 的维护说明在 `~/.local/share/grd-flow/maintenance/README.md`。
- V4 的补丁、重建说明和测试在 `~/Documents/Claude/ifreerdp-v4/source/`，V3.5 的在 `~/Documents/Claude/ifreerdp-v3.5/source/`，V3 的在 `~/Documents/Claude/ifreerdp-v3/source/`，部署文件在各自同级的 `deploy/`。编译依赖在 `~/Documents/Claude/ifreerdp-phase2/overlay/`。下一版沿用独立候选目录、空闲切换和超时回退，先验证备用访问与回滚，再切换。
- 本地上一轮工作区为 `~/Documents/Codex/2026-12-22/new-chat/`。客户端仓库及源码在 `work/ios-fork/`、`work/v2/` 和 `work/v2-verify/`。服务端维护包在 `work/maintenance/`，源码在 `work/grd/source/`。另有 51.1 源码，勿与已部署版本混用。
- 测试脚本在 `work/trial.py`、`work/pulse.py`、`work/results.py`、`work/v2measure/`，模拟测试在 `work/touch-test/v2/`。本地汇总为 `outputs/iFreeRDP-V2-vs-early.csv`。复测使用新的输出目录并检查停止标记、设备地址和分辨率。原始日志含网络标识，留在本机。不要提交凭据、私钥、地址或原始日志。

## 版本概要

详细说明在本机 `~/Documents/Claude/ifreerdp-<版本>/source/README.md`。

- **V5（服务端）**：检测滚动并提示编码器，加快大幅变化时的恢复和停手后的补清晰，按确认延迟使用 2–4 帧在途。
- **V5.1（服务端）**：编码器记住最多 4 张画面，切回时几乎不用重发；画面在显存内直接编码；突然出现的新内容单独选择画质。
- **V5.2（两端）**：AV1 编解码，不可用时依次退到 H.265、H.264；大跳后的大帧先降低画质再补清晰；首次进入使用最高画质；修复剪贴板乱码、重复记录和大段文字；增加麦克风开关。
- **V6（两端）**：
  - 颜色转换四舍五入，iPad 按亮度还原每个像素的颜色，彩色文字边缘更清楚。
  - 较慢线路上，整屏新内容分 6 块送出，从鼠标附近开始。
  - 触控板按像素滚动，支持横向和惯性。
  - 书签的 Advanced Settings 增加 Instant Scrolling (Beta)，默认关闭：手指一动先在本地移动画面，再由电脑的画面校正。真机上滚动时大量画面错乱，不再开发，应保持关闭。
  - 修复锁屏后进入时画面变糊。
  - iPad 和电脑在同一网络时解锁 120 帧，否则锁定 60 帧。隐私保护程序的虚拟屏为此增加 120 Hz 模式，默认仍为 60 Hz。

- **V6.1（两端）**：
  - AV1 连接时编码器记住最多 6 张画面，按显卡上限减少，少于 4 张时不用。H.265 仍为 4 张，更多会提高要求的解码等级。
  - 书签的 Advanced Settings 增加 Smooth Scrolling，默认打开。关闭后触控板和鼠标滚轮按整格滚动，只支持上下方向，没有惯性，Instant Scrolling 也不起作用。改动在下次连接时生效。
  - 超过 50 ms 没有绘制时，新画面到了就画，连续的画面仍按屏幕刷新的节奏画。
  - 画面需要先转换才能显示时，同一帧只转换一次。
  - Stats 增加一行 `Shown after`，显示两种绘制方式从解码完到显示的平均时间。

### V5.2 公司网络实测

2026-12-24 经 Tailscale，最短往返 19 ms，线路中位 1.8 MB/s，同一连接内交替比较。第一次出现的页面 AV1 比 H.265 少 14% 数据（1083 → 934 KB），切回看过的页面为 44 → 12 KB。滚动每帧数据没有减少（均为 18 KB），滚动 58 fps，打字延迟多 6.6 ms，但各轮波动很大。带大跳的滚动由 V5.1 的 12 fps 提高到 33 fps。

### V6 的验证状态

- 离线实验：文字边缘的色差降低约 85–90%，数据量变化在 1% 以内。分块的总数据量变化为 −14% 到 +6%，编码器为 libaom，不是显卡。
- 在无界面的 GNOME 中用真实服务端和 FreeRDP 客户端测试：同一网络时约 107–117 帧，离开后回到 60 帧，44 次重建画面流后连接未断。
- 真机确认：显卡上的新颜色转换与标准结果逐字节相同，画面和颜色正常，锁屏解锁后不再变糊，测量时没有花屏。
- 尚未验证：真机 120 帧，需要两台设备在同一网络。

### V6 公司网络实测

2026-12-24 经 Tailscale，最短往返约 19 ms，同一连接内交替打开和关闭分块，共两次，每次两轮。

- 第一次 8 页中 6 页分块：新页面首次看到内容的中位数为 256 → 136 ms，整页到齐为 256 → 287 ms，数据为 945 → 893 KB。
- 第二次估计的线路速度更高，8 页中只有 2 页分块，首次看到内容为 152 → 137 ms。预计 0.1 秒内能传完的页面不分块。
- 滚动 59–60 fps，每帧约 18 KB，QP 18，与 V5.2 相同。带大跳的滚动为 44–45 fps，V5.2 为 33 fps，两次测量的网络不同，不能全部归因于 V6。
- 切回看过的页面 4 次都被认出，只需 5–10 KB。

### V6.1 公司网络实测

2026-12-25 经 Tailscale，最短往返约 19 ms。先测 V6 一轮，切换后测 V6.1 两轮，表中为各页的中位数。负载为五个页面依次打开，再按同样顺序切回两遍，V6 只记 4 张时每次都刚好忘掉下一页。只在两三个窗口间切换时，两版差别不大。

| 切回看过的页面 | V6 | V6.1 |
|---|---:|---:|
| 认出的次数 | 0/10 | 20/20 |
| 数据，KB | 1123 | 25 |
| 首次看到内容，ms | 112 | 52 |
| 画面完全清晰，ms | 402 | 52 |

- 滚动 58 → 59 fps，每帧 18.3 → 17.7 KB，QP 均为 18。第一次打开的页面没有变化。
- 拖动每帧 18.0 → 13.7 KB，原因未查明，不能归因于 V6.1。
- iPad 的 Stats：停顿后立即绘制平均 17.1 ms（344 张），按刷新节奏绘制 18.8 ms（1530 张）。两组画面的情形不同，1.7 ms 不是严格对照的收益。
- 真机确认：滚动开关和日常使用正常，测量时没有花屏。
- 已知问题：Stats 的标签最多显示 6 行，最后的 Drawable 行显示不出来，需把 `RDPSessionViewController.m` 中的 `setNumberOfLines` 改为 7。

## V4：H.265 和零拷贝绘制

### 改动

以 V3.5 为基础，积压控制、动态 QP 和停手补清晰不变，对两种编码都有效。

- **协商：** iPad 能硬件解码 H.265 时声明 RDPGFX 11.2 能力（`HEVC:i420`）。不认识这一版本的服务端会忽略它并使用 H.264。11.2 能力版本和 HEVC420 编码标识没有公开文档，定义取自 FreeRDP 的 `WITH_GFX_AZURE`。
- **退回 H.264：** NVENC 无法创建 H.265 会话或编码失败时，服务端改用 H.264。iPad 连续三帧解码失败时关闭 H.265 并重连一次。
- **零拷贝：** AVC420 和 HEVC420 画面由 Metal 直接从解码器内存绘制到桌面纹理。遇到填充、复制、缓存或其他编码的指令时，先把画面转换到帧缓冲，再走 CPU 路径。
- **零拷贝需要 V4 服务端。** NVENC 的编码高度按 64 对齐，2752×2064 实际编码为 2752×2112。V3.5 让客户端先解码到独立的渲染表面再复制，画面不直接映射到输出，因此 Stats 的 `direct` 始终为 0。V4 对声明 H.265 的客户端直接解码到显示表面。
- `~/.local/libexec/grd-v4/hevc` 写 1 启用 H.265，写 0 关闭，重启服务后生效。关闭时等于 V3.5。
- 运行时开关：`$XDG_RUNTIME_DIR/grd-v4-no-hevc` 存在时在同一连接内改用 H.264，切换会产生一个 IDR。`grd-v3-trace` 的记录末尾标明实际编码。

### 同一连接 A/B

2026-12-23 经 Tailscale，两种编码交替顺序各测六轮，取各轮的中位数。两组都由 V4 服务端发送，因此只反映编码的差别，不含零拷贝的收益。延迟指服务端取得画面至收到客户端帧确认，不含 iPad 的绘制和显示。

| 场景 | 指标 | H.264 | H.265 |
|---|---|---:|---:|
| 滚动 | 延迟中位 / P95，ms | 144 / 203 | 138 / 203 |
| 滚动 | 编码帧率，fps | 13.8 | 14.1 |
| 滚动 | 平均帧，KB | 245 | 240 |
| 滚动 | 平均 QP | 30.7 | 26.1 |
| 滚动停手后 | 画面回到 QP 20 以下，ms | 776 | 507 |
| 拖动 | 延迟中位 / P95，ms | 79 / 123 | 68 / 97 |
| 拖动 | 编码帧率，fps | 26.8 | 30.4 |
| 拖动 | 平均帧，KB | 57 | 43 |
| 打字 | 延迟中位 / P95，ms | 39 / 52 | 42 / 56 |

- 滚动的 QP 在六轮中都更低，配对差的中位数为 -4.8。省下的流量被动态 QP 用于提高清晰度，所以帧大小几乎不变。
- 拖动的帧大小在六轮中都更小。延迟和帧率各有一轮变差，只能视为改善趋势。
- 打字延迟的配对差为 +3.1 ms，未达到预定的 3 ms 上限。增加主要出现在画面补清晰后的约 0.8 秒内，约 7 ms，此时 H.265 仍在补细节；之后约 2 ms。
- V3.5 当天早些时候的滚动延迟中位数为 209 ms、10.0 fps。V4 使用 H.264 时也达到 144 ms、13.8 fps，说明差别主要不来自 H.265。两次测量的网络状况不同，不能确定来自零拷贝还是网络。
- 真机确认 H.265 在使用，Stats 的 `direct` 持续增加。

### 验证与待确认

- `gfx.c` 的直接绘制与 CPU 路径对 720 组随机指令序列逐像素一致，解码器和界面为模型。H.265 拆包用真实 NVENC 码流测试，系统框架为模拟实现。
- 尚未测量 iPad 上的实际显示帧率和耗时变化。H.265 解码失败后的自动重连、长时间使用、前后台切换和旋转仍需在日常使用中确认。
- 剪贴板和断开锁屏的代码未改动，未单独复测。

测量脚本、探针和结果留在本机 `~/Documents/Claude/ifreerdp-v4/`。

## V3.5：积压控制、动态 QP 和停手后补清晰

### 改动

以 V3 为基础，编码预设和最多两帧在途不变。判断逻辑集中在 `src/grd-rdp-frame-governor.c`，不依赖硬件，可单独测试。

- **积压控制：** 未确认和未发送的字节合计超过上限时先不编码，有空位后取最新画面，已编码的帧不丢弃。上限为“网速 ×（平时往返时间 × 1.5 + 15 ms）”，下限 64 KB，安全上限 4 MB。网速取 `TCP_INFO` 的 `delivery_rate`，标记为 app-limited 的低速率样本不采用。取不到 `TCP_INFO` 时沿用 V3 的判断。
- **动态 QP：** 帧因发送队列等待达到 30 ms 才视为拥塞，状态保持 10 秒。拥塞期间，变化面积不小于画面 10% 的帧按之前的帧大小计算 QP，目标为约 70 ms 传完，范围 18 到 34。未拥塞时，大面积变化使用 QP 18，首次接管前由编码器决定。小变化沿用当前画面的 QP，避免光标闪烁触发整屏重发。
- **停手补清晰：** 大面积变化停止 0.25 秒且队列排空后，重发最后一帧，QP 每步降低 4，直到 18，每步等上一步送达。未拥塞时一步完成。补发范围包含所有仍模糊的区域，有新的大面积变化就停止，不产生关键帧。
- `~/.local/libexec/grd-v35/` 下的 `limit-backlog` 和 `control-qp` 写 1 启用，写 0 关闭，重启服务后生效。两项都关闭时等于 V3。
- 运行时开关位于 `$XDG_RUNTIME_DIR`：`grd-v35-no-backlog` 和 `grd-v35-no-qp` 存在时分别关闭对应功能，切换会重建编码器并产生一个 IDR。`grd-v3-trace` 存在时逐帧记录 QP、变化面积、网速和队列上限。

### NVENC 行为

P4 加超低延迟，驱动 620.85.02。

- 运行中可由 VBR 改为固定 QP 并逐帧调整，下一帧生效，不产生 IDR，每次约 0.02 ms。
- 固定 QP 改回 VBR 后，小变化会从约 QP 33 开始，先变糊。因此接管后保持固定 QP，关闭功能时重建会话。
- 合成滚动文字从 QP 32 补到 18，四步合计 1189 KB、单帧最大 317 KB，一步完成为 1051 KB。

### 同一连接 A/B

2026-12-23 经 Tailscale，三种模式轮换顺序各测四轮，取各轮的中位数。V3 为同一程序关闭两项功能。延迟指服务端取得画面至收到客户端帧确认。

| 场景 | 指标 | V3 | 只限积压 | 两项全开 |
|---|---|---:|---:|---:|
| 滚动 | 延迟中位 / P95，ms | 252 / 488 | 253 / 368 | 209 / 258 |
| 滚动 | 编码帧率，fps | 7.9 | 6.7 | 10.0 |
| 滚动 | 平均帧，KB | 447 | 477 | 310 |
| 滚动 | 平均 QP | 24.5 | 24.1 | 30.8 |
| 滚动停手后 | 画面回到 QP 20 以下，ms | 2.5 秒内通常未恢复 | 2.5 秒内通常未恢复 | 760 |
| 拖动 | 延迟中位 / P95，ms | 90 / 128 | 93 / 155 | 90 / 140 |
| 打字 | 延迟中位 / P95，ms | 50 / 86 | 49 / 97 | 42 / 54 |

- 与同组 V3 逐轮配对，两项全开时滚动延迟中位数降低 41 ms，未达到预定的 50 ms；P95 降低 231 ms，帧率增加 2.2 fps。停手后最慢 862 ms 恢复清晰，打字延迟没有增加。
- 滚动时的画面更糊是预期代价，可降低 `GRD_RDP_GOVERNOR_MAX_QP` 换取清晰度，但单帧和延迟会增大。
- 只限积压时滚动 P95 降低 71 ms，但延迟中位数没有改善，帧率减少约 1 fps。主要收益来自动态 QP。
- 拖动没有收益，P95 配对差为 +17.5 ms，四轮中三轮变差。
- 上限只按最低往返时间的 1.5 倍计算会使线路空转：吞吐由 3.6 降至 2.6 至 2.8 MB/s，帧率低于 V3。空闲时约 31 ms 的往返时间明显高于约 19 ms 的最低值。
- `delivery_rate` 约比实际吞吐高 18%，目标传输时间已计入这一偏差。
- 尚未在 iPad 与主机处于同一局域网时验证画质不低于 V3，脚本为 `~/Documents/Claude/ifreerdp-v3.5/v35-lan.sh`。剪贴板、断开锁屏和长时间重连仍需在日常使用中确认。

探针、`measure.py` 和结果留在本机 `~/Documents/Claude/ifreerdp-v3.5/`。

## V3：低延迟 NVENC 预设

### 改动

- 编码会话由驱动默认的旧预设改为 P4 加 `NV_ENC_TUNING_INFO_ULTRA_LOW_LATENCY`，明确关闭两遍编码、前瞻和 AQ。VBR、目标质量 22、无限 GOP 和颜色信息不变。预设不可用时自动改回原参数。
- 发送忙时的重试间隔由 10 ms 改为 3 ms，最多两帧在途不变。
- 参数由 `~/.local/libexec/grd-v3/` 下的 `preset`（1 到 4）和 `retry-ms`（1 到 10）决定，断开重连不会重新读取，需重启服务。
- 运行时开关位于 `$XDG_RUNTIME_DIR`：`grd-v3-off` 存在时使用 grd-flow 的参数，`grd-v3-trace` 存在时逐帧记录等待、准备、编码和发送耗时。驱动不支持运行中更换预设，切换会重建编码器并产生一个 IDR。

### 预设对比

用独立进程编码合成滚动文字，2752×2112，驱动 620.85.02。大小相对于旧预设，QP 固定为 26。

| 参数 | 编码中位，ms | 快滚 / 慢滚大小 |
|---|---:|---:|
| 旧默认预设 | 9.4 | 基准 |
| P2 | 2.7 | +21.0% / +4.9% |
| P3 | 4.9 | +26.7% / +1.6% |
| P4 | 4.9 | +0.3% / +0.1% |
| P4，参考帧限制为 1 | 4.9 | +30.7% / +3.4% |

- 参考帧数保持驱动默认值。限制为 1 不会加快编码，却会明显增大滚动画面。
- 参考帧限制为 1 时另测过两组：P1 在滚动时的帧大小超过旧预设十倍，P4 加高质量 tuning 与旧预设一样慢。
- 每帧注册和映射输入缓冲共约 0.17 ms，不值得缓存。
- 比较压缩率时，每组参数都要新建会话并从首帧起使用相同 QP。接在 VBR 之后测量会计入补画质的数据。

### 同一连接 A/B

2026-12-23 经 Tailscale，交替测量五轮 grd-flow 参数和四轮 V3，取各轮的中位数。延迟指服务端取得画面至收到客户端帧确认。

| 场景 | 指标 | grd-flow 参数 | V3 |
|---|---|---:|---:|
| 打字 | 编码中位，ms | 7.5 | 4.0 |
| 打字 | 延迟中位 / P95，ms | 44.8 / 66.0 | 40.7 / 67.4 |
| 拖动 | 编码中位，ms | 7.9 | 4.1 |
| 拖动 | 延迟中位 / P95，ms | 92.9 / 151.7 | 91.2 / 122.2 |
| 拖动 | 平均帧，KB | 64.9 | 66.5 |
| 滚动 | 编码中位，ms | 9.3 | 4.4 |
| 滚动 | 延迟中位 / P95，ms | 246 / 371 | 253 / 363 |
| 滚动 | 平均帧，KB | 442 | 450 |

- 预定标准为 P95 延迟稳定降低至少 3 ms 且帧大小增加不超过 5%。只有拖动满足。编码耗时在三种场景的每一轮都更低，且未发现确定的退步，因此决定保留。
- 滚动延迟主要由帧大小决定，相关系数约 0.9，编码省下的时间被网络排队抵消。各轮滚动内容不完全相同，帧大小逐轮配对的中位差为 +11.8%，受一轮偏小的对照影响，不能完全排除略有增大。
- 拖动和滚动时的发送等待没有缩短，看不出 3 ms 重试间隔的单独收益。
- 尚待在日常使用中确认清晰度、剪贴板、断开锁屏和长时间重连。

测量脚本 `measure.py`、探针和结果留在本机 `~/Documents/Claude/ifreerdp-v3/`。

## 第二阶段结论，候选版已移除

候选版在 grd-flow 上增加了按链路状态调整的单帧码率预算，以及停手后的清晰度补偿。它没有取得有效的 A/B 数据，不能判断有无收益，已从主机移除，代码未入库。iPad V2 和 grd-flow 均未因此改动。

### grd-flow 基线

2026-12-23 经 Tailscale，2752×2064，同一脚本三轮的中位数。滚动为 4 秒整窗文字滚动，拖动为 3 秒色块拖动。流量和排空时间含停手后约 3 秒。

| 指标 | 滚动 | 拖动 |
|---|---:|---:|
| 下行，MB | 14.4 | 4.8 |
| Send-Q 峰值，KB | 1178 | 336 |
| 未发送峰值，KB | 732 | 51 |
| TCP 平滑 RTT 中位 / P95，ms | 107 / 143 | 54 / 80 |
| 停手后 Send-Q 降至 10 KB 以下，秒 | 1.75 | 0.19 |

连接的最小 RTT 约 20 ms，因此连续滚动时存在明显排队。此处负载与前文 V2 对照不同，两组数字不能直接比较。

### NVENC 实测行为

用独立进程编码合成滚动文字得到，参数与 GRD 51.0 的会话一致，驱动 620.85.02。

- 运行中可重配置码率、VBV 和码率控制模式，不会触发 IDR。
- grd-flow 使用的旧预设不支持两遍编码，重配置会被拒绝。
- 只给现有 VBR 加上限时，QP 每帧约变化一级，画质骤降而预算大多用不完。CBR 加最低 QP 22 更合适。
- 单帧预算只是目标值。240、120、64、32 KiB 四档的平均帧大小为预算的 0.94、1.17、1.44、1.56 倍，单帧最高 2.92 倍。
- CBR 下静止画面每帧只改善一到两级 QP。补偿需改用固定 QP 逐次降低，每次等队列排空。整屏文字单次补偿最大约 400 KB，仍需限制突发。

### 下一步

1. 在家把 iPad 和电脑连到同一网络，运行 `~/Documents/Claude/ifreerdp-v61/v61-step.sh`，测 120 帧：滚动的 `load_fps` 接近 120 表示已解锁，`fps` 为实际送出的帧率。V6 的脚本不能在 V6.1 上运行。Metal last 只覆盖提交至呈现。若要严格比较原生触控 V1 和 V2，需补做 V1 同条件采样。
2. 一次只改一个变量，在同一连接内交替开关，至少四轮，比较 P95 延迟、排队恢复时间、流量、清晰度和重连稳定性。确保 NVENC、触控、单光标、剪贴板及隐私保护无回归。没有可重复收益时保留当前版本。
3. 测量前确认桌面已解锁、iFreeRDP 在前台且下行流量在增长。曾有一次 A/B 全程没有画面传输，八轮数据全部无效。
4. 切换脚本等待连接断开和隐私标记清除后才重启服务，曾等待约 9 分钟，具体条件未确认。应在日志中写明正在等待的条件。
5. 先完成 V3.5 的局域网画质验证，再查明拖动时 P95 延迟变差是否可重复。连续滚动的延迟仍由每帧传输量决定，V4 约为 240 KB，继续缩短编码时间收益有限。
6. 暂缓独立 UDP 和 FEC：公司网络约 182 MB 的传输中 TCP 重传约为 0。

可参考 [Selkies 的拥塞控制](https://github.com/selkies-project/selkies)、[KRdp 的 VideoStream](https://invent.kde.org/plasma/krdp) 和 [NVENC 编程指南](https://docs.nvidia.com/video-technologies/video-codec-sdk/13.0/nvenc-video-encoder-api-prog-guide/index.html)，复用代码前核对许可证。基线脚本、探针和结果留在本机 `~/Documents/Claude/ifreerdp-phase2/`。
