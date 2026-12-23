# iFreeRDP V2 交接与下一步优化

更新于 2026-12-23。**当前稳定基线为已装机的 iPad V2 和 Fedora 用户级 grd-flow 服务。** 后台返回两次均能恢复画面，长一些的那次发生了自动重连。下一步建议固定 V2，先补服务端基线，再单独测试拥塞时的帧率和码率控制。第二阶段尚未实施。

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
journalctl --user -b -u "$unit" --no-pager | grep -E 'RDP.Flow|embedded cursor|CapsAdvertise|RDP.INPUT' | tail
```

- 当前目录为 `~/.local/libexec/grd-flow/`，服务覆盖文件为 `~/.config/systemd/user/gnome-remote-desktop.service.d/95-flow.conf`。启动时检查 RPM 和候选程序。当前帧窗口为 2，未发送阈值 65,536 字节。该阈值不会硬性限制整个 Send-Q。
- 维护说明在 `~/.local/share/grd-flow/maintenance/README.md`。现有 `~/.local/libexec/grd-flow/rollback` 会回退到更早的 grd-embedded 版本。下一版应单独备份当前可用的 grd-flow 二进制、配置和脚本，提供回到 grd-flow 的路径。使用独立候选目录、空闲切换、超时回退，先验证备用访问与回滚，再切换。
- 本地上一轮工作区为 `~/Documents/Codex/2026-12-22/new-chat/`。客户端仓库及源码在 `work/ios-fork/`、`work/v2/` 和 `work/v2-verify/`。服务端维护包在 `work/maintenance/`，源码在 `work/grd/source/`。另有 51.1 源码，勿与已部署版本混用。
- 测试脚本在 `work/trial.py`、`work/pulse.py`、`work/results.py`、`work/v2measure/`，模拟测试在 `work/touch-test/v2/`。本地汇总为 `outputs/iFreeRDP-V2-vs-early.csv`。复测使用新的输出目录并检查停止标记、设备地址和分辨率。原始日志含网络标识，留在本机。不要提交凭据、私钥、地址或原始日志。

## 第二阶段建议，尚未部署

1. 固定 V2 和原生分辨率，先跑当前 grd-flow 基线。加入连续滚动、窗口拖动、阅读静止和前后台切换。每轮记录输入、链路类型、空闲 RTT、吞吐、Send-Q、notsent、重传和停手后恢复时间。用 Stats 补充客户端观测，Metal last 只覆盖提交至呈现。若要严格比较原生触控 V1 和 V2，需补做 V1 同条件采样。
2. 从 `src/grd-hwaccel-nvidia.c`、`src/grd-rdp-dvc-graphics-pipeline.c` 和维护包的 `flow.patch` 入手。现有 NVENC 使用 VBR、目标质量 22，平均和最大码率字段为 0。参考 [NVENC 官方低延迟与码率控制指南](https://docs.nvidia.com/video-technologies/video-codec-sdk/13.0/nvenc-video-encoder-api-prog-guide/index.html)，先验证驱动能力，再试有上限的编码预算，保留原配置开关。
3. 一次只改一个变量。先以实际队列和 RTT 增量调整发送预算与帧率，拥塞时快速缩减，恢复时缓慢增加。再评估低延迟编码参数、动态码率及静止后的文字清晰度补偿。限制补偿帧突发，确保末帧更新完整。暂缓 HEVC、AV1、独立 UDP 和完整零拷贝。
4. 用交替多轮对照检查 P95 延迟、排队恢复时间、流量、清晰度和重连稳定性。确保 NVENC、触控、单光标、剪贴板及隐私保护无回归。没有可重复收益时保留当前稳定版。
