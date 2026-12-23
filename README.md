# iFreeRDP 3.35.0 — iPadOS ARM64 SideStore Build

Builds `iFreeRDP` for physical iPadOS/iOS `arm64` devices from official [FreeRDP 3.35.0](https://github.com/FreeRDP/FreeRDP/tree/3.35.0) (`61927fa6a2a2176434cf9135bb70a0081da05e48`) following `docs/README.ios` on GitHub Actions (`macOS + Xcode`).

## GNOME embedded cursor and native touch

This build expects the remote desktop to render the cursor in its video. The local pointer overlay is removed, so a server without an embedded cursor may show no arrow. Trackpad and mouse input remain enabled.

When the RDPEI channel opens, direct finger contacts go to the remote OS. Try one-finger scrolling and two-finger pinch in a touch-aware application. Three-finger tap is reserved for the toolbar. Stats shows `RDPEI` for an open channel or `Mouse` for the original gesture fallback. This indicator does not confirm that an application recognizes a particular gesture.

To roll back, reinstall the original build from commit `bd273cb`.

## Key Features & Customizations

1. **Hardware H.264 & RDPGFX (`AVC444` + `AVC420`)**:
   - Enables direct Apple `VideoToolbox.framework` hardware H.264 decoding (`WITH_APPLE_VIDEOTOOLBOX=ON`) plus `FFmpeg 8.1` H.264 + `h264_videotoolbox` (`WITH_FFMPEG=ON`, `WITH_VIDEO_FFMPEG=ON`, `WITH_FFMPEG_HWACCEL=ON`, `WITH_SWSCALE=ON`).
   - Fixes FreeRDP 3.x `/gfx` CLI option generation in `RDPSession.m` so enabling `H264` negotiates **both `AVC444` (`v1` & `v2`) and `AVC420` (`AVC-mixed` + `Progressive` fallback)** simultaneously — required for seamless negotiation with Fedora `gnome-remote-desktop` (NVENC / VAAPI / software H.264).
2. **Native iPad Pro `2752×2064` Retina Resolution & 120Hz ProMotion**:
   - Preserves the stock `iFreeRDP` UI, trackpad/mouse, hardware/on-screen keyboard, and bidirectional clipboard (`CLIPRDR`, including Split View / Stage Manager pasteboard observer).
   - Supports full `2752×2064` native Retina resolution both automatically (`Automatic` + dynamic `/disp` resize on rotation) and via explicit `2752x2064` / `2732x2048` / `2420x1668` / `2388x1668` presets.
   - Enables `60–120Hz` ProMotion `CADisplayLink` frame delivery and preserves fractional trackpad scroll remainder for smooth scrolling.
3. **First-Test Live Diagnostics HUD**:
   - Tap the **speedometer (`Stats`)** icon in the top session toolbar (toggle toolbar via 3-finger tap) to display a non-interactive pass-through HUD showing:
     - Active resolution & color depth (`2752x2064 (32bpp)`)
     - Confirmed RDPGFX version (`GFX 107` / `104` / `81`), active codec (`AVC444v2` / `AVC444` / `AVC420` / `Progressive`), and active hardware decoder backend (`[VideoToolbox]` / `[libavcodec]`)
     - Real-time RX/TX bitrate (`Mbps` / `kbps`), cumulative RX traffic (`MB`), and RTT (`ms`)
     - Decoded FPS, average/peak decode latency (`ms`), unacknowledged frame queue (`unack`), and per-codec frame counts (`444`, `420`, `prog`).
4. **SideStore Sideload Ready**:
   - All dynamic libraries are packaged as flat iOS `.framework` bundles under `Payload/iFreeRDP.app/Frameworks/` (no symlinks or `Versions/` directories), verified for pure `arm64` `IOS` platform, and ad-hoc signed ready for SideStore signing.
