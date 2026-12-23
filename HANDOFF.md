# iFreeRDP V2 交接与下一步优化

更新于 2026-12-23。**当前版本为已装机的 iPad V2 和 Fedora 用户级 grd-v35 服务（V3.5），服务端回滚点依次为 grd-v3 和 grd-flow。** 后台返回两次均能恢复画面，长一些的那次发生了自动重连。grd-v3 在 grd-flow 上更换了 NVENC 预设，编码耗时约减半，连续滚动时的网络排队没有改善。V3.5 在 grd-v3 上限制发送队列积压，拥塞时提高大面积变化的压缩率，停手后补回清晰度；滚动帧率和 P95 延迟改善，代价是滚动时画面更糊。第二阶段的动态帧率和动态码率候选版已移除，未取得有效对照数据。

## 从哪里继续

| 版本 | 代码和构建 | 用途 |
|---|---|---|
| V2 | [2e8e9de](https://github.com/Tim-Zhang591741/iFreeRDP-3.35.0-iPadOS/commit/2e8e9def0b6880225e54f5235ed18832ae4bfe1e) · [成功构建](https://github.com/Tim-Zhang591741/iFreeRDP-3.35.0-iPadOS/actions/runs/51228423801) | 当前安装版，分支 `build/ipados-v2-resume` |
| 原生触控 V1 | [771d57a](https://github.com/Tim-Zhang591741/iFreeRDP-3.35.0-iPadOS/commit/771d57adf816e959ee85a714eefc7b83b80d8247) · [成功构建](https://github.com/Tim-Zhang591741/iFreeRDP-3.35.0-iPadOS/actions/runs/51219741869) | 客户端回滚点，分支 `build/ipados-native-touch` |
| 早期 H.264 版 | [bd273cb](https://github.com/Tim-Zhang591741/iFreeRDP-3.35.0-iPadOS/commit/bd273cb42742237b08696c64ec5f48d66dc02854) · [成功构建](https://github.com/Tim-Zhang591741/iFreeRDP-3.35.0-iPadOS/actions/runs/51022534963) | 09:20 的网络对照样本，尚未加入 RDPEI |

- 仓库存放构建脚本和累计补丁。在上述 V2 提交基础上新开分支，避免从默认分支丢失定制改动。修改前先查 GitHub 上游和已有实现。
- [工作流](.github/workflows/build-ipados-ipa.yml) 拉取 [FreeRDP 3.35.0](https://github.com/FreeRDP/FreeRDP/tree/61927fa6a2a2176434cf9135bb70a0081da05e48)，应用 [累计补丁](patches/ifreerdp-3.35.0-ipados-h264-2752x2064.patch)，使用 Xcode 编译 ARM64，再由 [打包脚本](scripts/package_and_verify_ipa.sh) 检查并生成 SideStore IPA。修改后从干净上游重新执行 git apply --check 和实际应用，确认无遗漏。推送到 build/** 将触发构建。
- 原始 V2 IPA 的 SHA-256 为 `4b9bbd695e887366611ae387f4b584541db4742e8731150bd9129d474579fa91`。校验对象为 SideStore 重签名前的 IPA。Actions 产物保留 30 天，过期可按固定提交重建。两版应用标识相同，回退时用 SideStore 安装 V1，先保留书签和连接配置。

## 现有功能及代码位置

保留 2752×2064 原生分辨率、60 Hz 虚拟桌面、H.264 硬件路径、单鼠标、原生触控、妙控键盘和触控板、剪贴板、三指工具栏及 Stats。iPad 本地调度最高 120 Hz，实际远端帧率需另测。单鼠标依赖服务端把光标嵌入视频，连其他服务器可能看不到箭头。

以下路径均相对于应用补丁后的 FreeRDP 源码。

| 文件 | 已实现与注意事项 |
|---|---|
| `client/iOS/Views/RDPSessionView.m` | 手指走 RDPEI，最多同时转发两指，三指预留工具栏。合并待更新区域，每个纹理限制一个 GPU 读取任务。暂时拿不到 drawable 时保留更新并重试，回前台重建纹理并整屏重绘。 |
| `client/iOS/Controllers/RDPSessionViewController.m` | 处理 App 和 Scene 前后台事件、触点取消、触控板滚轮和 Stats。RDPEI 不可用时用原鼠标手势。 |
| `client/iOS/FreeRDP/ios_freerdp_events.m` | 定长输入记录和 WinPR 事件唤醒，每批最多 32 条。合并连续移动，保留按下、释放、取消和键盘边界。后台通过 FreeRDP 的 gdi_send_suppress_output 暂停输出。 |
| `client/iOS/FreeRDP/ios_freerdp.m` | 保留原 DecodeResult 统计。跨后台恢复时，首张成功画面前检测到两次 AVC 解码失败，可尝试一次重连。普通网络断线另有自动重连路径。 |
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

- 当前目录为 `~/.local/libexec/grd-v35/`，服务覆盖文件为 `~/.config/systemd/user/gnome-remote-desktop.service.d/97-v35.conf`。帧窗口为 2，发送队列上限随网速变化，见 V3.5 一节。
- 启动时检查 RPM 版本和候选程序，不通过就交给上一版的启动脚本，顺序为 grd-v35、grd-v3、grd-flow。异常退出会写入 `disabled` 标记，下次启动使用上一版。因此不要删除 `~/.local/libexec/` 下的 `grd-v3/`、`grd-flow/`，以及 `96-v3.conf` 和 `95-flow.conf`。系统升级 gnome-remote-desktop 或 freerdp-libs 后 V3.5 和 V3 会自动停用，需按新版本重建。
- 从 V3.5 回到 V3：运行 `~/Documents/Claude/ifreerdp-v3.5/v35-back.sh` 或 `~/.local/libexec/grd-v35/rollback`，再断开 iPad 约 15 秒。
- 从 V3 回到 grd-flow：先按上一条回到 V3，再运行 `~/Documents/Claude/ifreerdp-v3/v3-back.sh` 或 `~/.local/libexec/grd-v3/rollback`，再断开 iPad 约 15 秒。切换只在连接断开后进行。`~/.local/libexec/grd-flow/rollback` 会回退到更早的 grd-embedded 版本。
- grd-flow 的二进制、配置和脚本已备份到 `~/.local/share/grd-flow-backups/20261223-141909/`，其中 `restore.sh` 默认只做检查，加 `--apply` 才会恢复并重启服务，有活动连接时拒绝执行。grd-flow 的维护说明在 `~/.local/share/grd-flow/maintenance/README.md`。
- V3.5 的补丁、重建说明和测试在 `~/Documents/Claude/ifreerdp-v3.5/source/`，V3 的在 `~/Documents/Claude/ifreerdp-v3/source/`，部署文件在各自同级的 `deploy/`。编译依赖在 `~/Documents/Claude/ifreerdp-phase2/overlay/`。下一版沿用独立候选目录、空闲切换和超时回退，先验证备用访问与回滚，再切换。
- 本地上一轮工作区为 `~/Documents/Codex/2026-12-22/new-chat/`。客户端仓库及源码在 `work/ios-fork/`、`work/v2/` 和 `work/v2-verify/`。服务端维护包在 `work/maintenance/`，源码在 `work/grd/source/`。另有 51.1 源码，勿与已部署版本混用。
- 测试脚本在 `work/trial.py`、`work/pulse.py`、`work/results.py`、`work/v2measure/`，模拟测试在 `work/touch-test/v2/`。本地汇总为 `outputs/iFreeRDP-V2-vs-early.csv`。复测使用新的输出目录并检查停止标记、设备地址和分辨率。原始日志含网络标识，留在本机。不要提交凭据、私钥、地址或原始日志。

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
- 用户确认保留 V3.5。滚动时的画面更糊是预期代价，可降低 `GRD_RDP_GOVERNOR_MAX_QP` 换取清晰度，但单帧和延迟会增大。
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

1. 固定 V2 和原生分辨率，用上述脚本复测基线，再补充阅读静止、前后台切换和弱网。Metal last 只覆盖提交至呈现。若要严格比较原生触控 V1 和 V2，需补做 V1 同条件采样。
2. 一次只改一个变量，在同一连接内交替开关，至少四轮，比较 P95 延迟、排队恢复时间、流量、清晰度和重连稳定性。确保 NVENC、触控、单光标、剪贴板及隐私保护无回归。没有可重复收益时保留当前版本。
3. 测量前确认桌面已解锁、iFreeRDP 在前台且下行流量在增长。曾有一次 A/B 全程没有画面传输，八轮数据全部无效。
4. 切换脚本等待连接断开和隐私标记清除后才重启服务，曾等待约 9 分钟，具体条件未确认。应在日志中写明正在等待的条件。
5. 先完成 V3.5 的局域网画质验证，再查明拖动时 P95 延迟变差是否可重复。连续滚动的延迟仍由每帧传输量决定，V3.5 已将其降至约 310 KB，继续缩短编码时间收益有限。
6. 暂缓 HEVC、AV1、独立 UDP 和完整零拷贝。

可参考 [Selkies 的拥塞控制](https://github.com/selkies-project/selkies)、[KRdp 的 VideoStream](https://invent.kde.org/plasma/krdp) 和 [NVENC 编程指南](https://docs.nvidia.com/video-technologies/video-codec-sdk/13.0/nvenc-video-encoder-api-prog-guide/index.html)，复用代码前核对许可证。基线脚本、探针和结果留在本机 `~/Documents/Claude/ifreerdp-phase2/`。
