# iFreeRDP 3.35.0 — iPadOS ARM64 SideStore Build

Builds `iFreeRDP` for physical iPadOS/iOS `arm64` devices from official [FreeRDP 3.35.0](https://github.com/FreeRDP/FreeRDP/tree/3.35.0) (`61927fa6a2a2176434cf9135bb70a0081da05e48`) following `docs/README.ios` on GitHub Actions (`macOS + Xcode`).

## V2 display recovery and input latency

The iPad client requests output suppression while backgrounded. On activation it resumes server output and redraws the whole local desktop even when its dimensions have not changed. If the H.264 decoder reports two failures before the first resumed picture, the client can make one automatic reconnect attempt. The desktop may require unlocking. This fallback does not run just because a desktop is idle.

Display updates share one pending damage rectangle and one GPU reader per texture. Temporarily unavailable drawables keep the last dirty area scheduled. The input queue batches fixed-size records, coalesces only consecutive motion and preserves button, key and touch boundaries. Trackpad scrolling follows the fingers by the pixel in both directions, with inertia. A mouse wheel still scrolls in steps.

Stats adds base RTT, pending input bytes, merged moves, video recovery attempts, Metal presentations per second, last submit-to-present time, merged redraws and drawable retries. Presentation time excludes network and decode latency.

### Device checks

- Switch away from an idle desktop for 5 seconds. Return, move the pointer, and type.
- Repeat while scrolling, then after 60 seconds in the background. Check the desktop updates and the native resolution is restored after rotation.
- Check one-finger scrolling, two-finger gestures, session menu, three-finger tap, keyboard, text and image clipboard, wheel direction and the pointer.
- Check the Stats overlay for RDPEI, the active AVC, HEVC or AV1 codec and fresh Metal presentations during motion.

## Local pointer and native touch

The app draws the mouse pointer itself and moves it as soon as the trackpad or mouse moves, without waiting for a picture from the server. The server only sends the image of the pointer, so its theme, size and shape are those of the remote desktop. The pointer is hidden when the desktop hides it, for example after a touch.

A matching `gnome-remote-desktop` (the patch is in [`server/`](server/README.md)) leaves the pointer out of the picture when the client announces a color pointer cache of 17 entries, a cache that is not used otherwise. Other builds of the server keep drawing the pointer into the picture and tell the app to hide its own, so there is only one pointer in both cases. Turn off **Local Pointer** in the advanced bookmark settings to let the server draw it again.

When something on the computer moves the pointer, the server sends the new position. The app can not move the pointer of iPadOS, so the remote pointer continues from its own place, up to twice as fast or half as fast as the trackpad until both are at the same place again.

On iPadOS 18 and later, the app also asks the system to show each move one screen refresh earlier. It only does so while the pointer moves, because this takes more power. Pictures of the desktop are shown as before, unless **Early Display (Beta)** is on.

While a window is dragged, it follows the pointer with the delay of the connection.

When the RDPEI channel opens, direct finger contacts go to the remote OS. Try one-finger scrolling and two-finger pinch in a touch-aware application. Three-finger tap is reserved for showing and hiding the session menu. Stats shows `RDPEI` for an open channel or `Mouse` for the original gesture fallback. This indicator does not confirm that an application recognizes a particular gesture.

## Network outages and other apps

The session goes on after a network outage of up to 60 seconds. When nothing arrives for 3 seconds, the app shows **Waiting for Network**. The matching server sends again every second, so the first picture is usually back within a second after the network. The app connects again by itself if

- iPadOS has another address now, for example after a change from Wi-Fi to mobile data,
- the outage was longer than 8 seconds and what the app sends does not arrive 1.5 seconds after the first data has come back, because iPadOS waits longer and longer before it sends again,
- nothing has arrived for 65 seconds.

Outages are only noticed with servers that measure the round trip time all the time, as `gnome-remote-desktop` does.

In another app or with the screen locked, the session goes on for up to 10 minutes. The server sends no pictures in that time. The app plays silence, because iPadOS suspends apps without sound; the sound of other apps goes on. With **Play Sound** on, so does the sound of the remote desktop, and the app keeps running for as long as there is sound. iPadOS may still suspend the app. In that case, and after 10 minutes, it connects again on return.

## Sound

**Play Sound**, off by default in the performance settings of a bookmark, plays the sound of the remote desktop on the iPad. The sound is not compressed and takes about 190 KB/s while something plays. It follows the volume of the computer, whose own speakers stay on.

The app starts with about 10 ms of sound in reserve. After a pause of the network it keeps as much as that pause took, so that the next one is not heard. When the reserve was not needed for 30 seconds, the app plays 0.3 % faster, or 1 % if it is large, until it is small again. The last line of the first part of Stats shows the reserve, how often the sound stopped and the current change of speed. A matching server sends sound as soon as it is there and at 48 kHz, so that nothing is resampled on the way. Bluetooth headphones add their own delay.

To roll back, install an older build over the current one: V7 is commit `4eeec3f`, V6.6 is commit `661e3ae`, V6.5 is commit `d41e106`, V6.4 is commit `901f2f0`, V6.1 is commit `4f328cb`, V5.2 is commit `34cc00f`, V4 is `d07ae90`, V2 is commit `2e8e9de`, the first native-touch build is `771d57a`.

## Key Features & Customizations

1. **Hardware H.264 & RDPGFX (`AVC444` + `AVC420`)**:
   - Enables direct Apple `VideoToolbox.framework` hardware H.264 decoding (`WITH_APPLE_VIDEOTOOLBOX=ON`) plus `FFmpeg 8.1` H.264 + `h264_videotoolbox` (`WITH_FFMPEG=ON`, `WITH_VIDEO_FFMPEG=ON`, `WITH_FFMPEG_HWACCEL=ON`, `WITH_SWSCALE=ON`).
   - Fixes FreeRDP 3.x `/gfx` CLI option generation in `RDPSession.m` so enabling `H264` negotiates **both `AVC444` (`v1` & `v2`) and `AVC420` (`AVC-mixed` + `Progressive` fallback)** simultaneously — required for seamless negotiation with Fedora `gnome-remote-desktop` (NVENC / VAAPI / software H.264).
   - Offers H.265 (`HEVC` 4:2:0) on top of these when the iPad decodes it in hardware. Servers that do not know it keep using H.264. If HEVC pictures fail to decode three times in a row, the app reconnects once with H.264 only.
   - Offers AV1 on iPads with an AV1 hardware decoder. It falls back to HEVC, then H.264, in the same way.
   - Also offers AV1 with 10-bit samples (4:2:0) if the hardware decodes it. This is a custom capability flag that only a matching server uses. If such pictures fail to decode, the app reconnects with 8-bit AV1 first.
   - Restores the colour of each pixel from the brightness around it, so the edges of coloured text stay sharp with 4:2:0 video.
   - Draws decoded `AVC420` and `HEVC420` pictures straight from the decoder's memory with Metal. Other codecs, and devices where this is not available, go through the CPU framebuffer. So do pictures the server has decoded to a separate surface and then copied to the visible one, as `gnome-remote-desktop` does by default when NVENC pads the picture.
2. **Native iPad Pro `2752×2064` Retina Resolution & 120Hz ProMotion**:
   - Preserves the stock `iFreeRDP` UI, trackpad/mouse, hardware/on-screen keyboard, and bidirectional clipboard (`CLIPRDR`, including Split View / Stage Manager pasteboard observer).
   - Copies text and images (PNG, JPEG) in both directions. Images from the iPad are scaled down to at most 6 megapixels and 3 MB.
   - One **session menu** button holds the keyboard, statistics and disconnect buttons. Drag it to any place along the edges of the screen; it stays there. It has the same glass look as the keyboard bar and the window that is shown while connecting. Disconnecting takes a second tap to confirm.
   - Supports full `2752×2064` native Retina resolution both automatically (`Automatic` + dynamic `/disp` resize on rotation) and via explicit `2752x2064` / `2732x2048` / `2420x1668` / `2388x1668` presets.
   - Enables `60–120Hz` ProMotion `CADisplayLink` frame delivery.
   - **Instant Scrolling (Beta)**, off by default in the advanced bookmark settings, moves scrolled content before the picture from the server arrives and corrects it afterwards. It needs a server that reports how far the content moved.
   - **Early Display (Beta)**, off by default in the same place, shows pictures one screen refresh earlier. Scrolling reacts faster, but there are fewer pictures per second, and typing can get slightly slower. It needs iPadOS 18.
   - **Microphone**, off by default in the same place, lets the remote desktop record from the iPad.
3. **First-Test Live Diagnostics HUD**:
   - Open the session menu (shown and hidden with a 3-finger tap) and tap the **speedometer** icon to display a non-interactive pass-through HUD showing:
     - Active resolution & color depth (`2752x2064 (32bpp)`)
     - Confirmed RDPGFX version (`GFX 107` / `104` / `81`), active codec (`AV1 10-bit` / `AV1` / `HEVC420` / `AVC444v2` / `AVC444` / `AVC420` / `Progressive`), and active hardware decoder backend (`[VideoToolbox]` / `[libavcodec]`)
     - Real-time RX/TX bitrate (`Mbps` / `kbps`), cumulative RX traffic (`MB`), and RTT (`ms`)
     - Decoded FPS, average/peak decode latency (`ms`), unacknowledged frame queue (`unack`), and per-codec frame counts (`265`, `444`, `420`, `prog`).
     - `direct`: pictures drawn without a copy through the CPU framebuffer.
4. **SideStore Sideload Ready**:
   - All dynamic libraries are packaged as flat iOS `.framework` bundles under `Payload/iFreeRDP.app/Frameworks/` (no symlinks or `Versions/` directories), verified for pure `arm64` `IOS` platform, and ad-hoc signed ready for SideStore signing.
