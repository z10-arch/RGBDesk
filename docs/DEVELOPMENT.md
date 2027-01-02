# Development and handoff

## Layout

- Root Dockerfiles and desktop configurations recreate the original Ubuntu 24.04 TailRemote-based test desktop and browser prototype.
- `native/server.c` implements authentication, input, frame comparison, lossless/JPEG updates, network adaptation, profiles, audio and session lifecycle.
- `native/avc-server.h` implements FFmpeg/x264/x265 video encoding.
- `native/client.cpp` implements the Windows native client, reconnect, viewer controls, scroll smoothing, viewport negotiation, WIC decoding and audio.
- `native/connect-ui.h` shows the connection window before the viewer. The user enters the instance address, then the access key. `native/client.rc` and `native/client.manifest` enable the Windows visual styles for that window.
- `native/session-bar.h` draws the fullscreen connection bar. A new session starts fullscreen with that bar pinned. The bar can be dragged along the top edge and resized from either side. Release hides the bar, and moving the pointer to the top edge shows it again. Ctrl+Alt+Home shows the bar. Ctrl+Alt+Break switches fullscreen and windowed mode. Pin keeps the bar visible. The bar can minimize, restore the window, or close the session.
- `native/avc-client.h` implements Media Foundation DXVA decoding and CPU fallback.
- `native/gpu-render.h` implements shared D3D11 decoding/processing, Direct2D and DXGI presentation with partial texture updates.
- `native/patch-wheel.py`, `native/patch-gnome.py` and `native/mutter-session.h` integrate the Wayland input and Mutter backend into the pinned TailRemote source at build time. The GNOME patch sends discrete Mutter wheel steps and binds pointer focus before the first wheel of a session.
- `native/gnome-entrypoint.sh` applies `TZ` to `/etc/localtime` when that zone exists, then starts container-local D-Bus/logind and GNOME Shell with no fixed monitor. Mutter creates the virtual monitor when the client connects.
- `vendor/` holds the complete upstream v2.4.0 source archive and notices. SHA-256 of the archive: `cb18e41458ad84ba39604c1ddb3c3c9b2c5162d65881bff6dd85a6d45dd10f4e`.
- Build outputs and local configuration live under `dist/` and are ignored by Git.

## Architecture

```mermaid
flowchart LR
    A["Sway or GNOME Wayland"] --> B["Capture (wlroots or Mutter/PipeWire)"]
    B --> C["Native Linux server: region comparison"]
    C --> D["Lossless RGB / PNG"]
    C --> E["H.264 / HEVC / JPEG"]
    F["PipeWire audio"] --> G["Authenticated VPN TCP"]
    D --> G
    E --> G
    G --> H["Native Windows viewer"]
    H --> I["Media Foundation / WIC"]
    I --> J["D3D11 color conversion and DXGI presentation"]
    H --> K["Input, resize, profile, codec controls"]
    K --> G
```

The server forks a session worker per accepted authenticated connection and currently waits for that connection before accepting another viewer. The compositor is a separate process, so reconnecting a viewer retains the Linux desktop. Sway uses a headless output. GNOME uses Mutter's native remote desktop/screencast interface in a dedicated, owned Docker session. GNOME monitor size is negotiated over PipeWire and can be changed while connected.

Static content uses RGB run updates or PNG. Large moving areas switch to software H.264 or optional HEVC, with JPEG fallback. The Windows client uses WIC for image decoding, Media Foundation for video decoding, and a D3D11 video processor for NV12 → RGB where the driver permits. The shared-device path presents via Direct2D/DXGI without reading decoded video back to CPU. Otherwise the client uses a CPU conversion or image fallback. On video exit the server restores the whole desktop losslessly. The renderer requests exact 1:1 mapping and uses linear interpolation only when the viewport cannot match.

## Build

`sh build-all.sh` builds the base desktop image, pinned upstream source + browser prototype, VPN base, native tools, native server, GNOME image and Windows binaries. The compiler is MinGW-w64 inside Docker. A clean build downloads Ubuntu packages and Firefox; package versions can vary with updates. Upstream TailRemote source is pinned and checksum verified. Source build and runtime stages currently contain build tools; reducing image size is future work.

To rebuild just the Windows task after the tool image is available, run `sh native/build.sh`. It compiles `native/client.rc` with windres, links the connection window, and produces x64 PE executables in `dist`.

For server-only rebuilds, run `docker build -t rgbdesk:server native` and `docker build -f native/Dockerfile.gnome -t rgbdesk:gnome native`. Use a spare port for testing with `RGB_PORT` and `--port=NNNN` on the viewer. Use a separate desktop volume for destructive tests.

For the historical browser experiment, build through `rgbdesk:vpn-base` and run that image with `--network host --shm-size=2g -e TR_VPN_IP=YOUR_VPN_IP`. The web UI is listening on port 7445 and logs its access link. The browser overlay is experimental and uses CPU pixel comparisons and PNG requests. The native viewer/server are the main path.

## Test record (Dec 23–24, 2026)

- Verified direct viewer authentication, Sway 1920×1080, Firefox and PipeWire.
- Browser prototype introduced full-screen then region-based PNG refinements; there were visible blur and CPU overhead issues in the user's real browser. A wlroots pointer-axis assertion caused a Sway crash, after which scroll event handling and restart supervision were changed.
- Native client first used JPEG 4:4:4 + PNG; a full-stream lossless mode consumed excessive bandwidth on continuous video. Motion detection, frame markers, x264 and later x265 were introduced.
- H.264 stream test produced 283 frames in six seconds; FFmpeg decoded the captured stream. HEVC test produced 285 HEVC frames during a seven-second mixed run and FFmpeg decoded successfully. These were controlled synthetic video tests, not a 60 FPS guarantee for YouTube.
- Owner confirmed GPU acceleration working on their Windows PC after H.264 integration. GPU color conversion path was implemented later; actual hardware video processor behavior needs explicit Windows testing.
- An approximately 2 Mbps reader throttling test reduced the bitrate target from 8 Mbps to 1.5 Mbps and frame interval to 33 ms. This was not a full network impairment matrix.
- Automatic reconnection was tested under Wine by terminating the server's connection worker. Desktop rendering resumed.
- GNOME native screencast delivered 1920×1080 lossless screen frames and a remotely typed terminal command. GNOME apps were added to the image.
- A profile test confirmed requested FPS caps and Auto idle Efficient, interaction Balanced, motion Extreme. Three slow wheel detents in Firefox moved 108 px on Sway and 107 px on GNOME. Real PC scrolling feel remains feedback-driven.
- DCV display layout was 1920×992 while RGBDesk GNOME previously fixed 1920×1080. Fractional nearest-neighbor scaling was a major discrepancy. New client requests the drawable viewport; server tested live resize from 1920×992 to 1920×1080, 1600×900 and back. All acknowledged sizes received a complete lossless frame.
- A controlled Wine fullscreen screenshot, reconstructed from the actual lossless packets in the same connection, matched all 1,259,520 pixels below the top 40 rows at 1280×1024. This proves the tested lossless render path can match the source. The owner's physical monitor and DCV comparison must still be verified.

## Known limitations

Software server encoding on CPU means 60 FPS is workload dependent, especially for 4K/HEVC content. Dynamic resize is implemented for native GNOME, while Sway currently negotiates at login. Odd viewport dimensions are rounded down to even pixels. GPU fallback and device loss need additional regression coverage. Client renders at desktop resolution; actual font rendering and DPI also affect the perceived appearance. GNOME has no GDM lock-screen integration in the dedicated headless test container. The experimental protocol is single-viewer and relies on VPN encryption. Clipboard, file transfer, multi-monitor, production installer and updater remain outstanding. No physical-Windows automated GPU test exists.

Do not publish `access.key`, `.key`, `server.txt`, environment secrets or bundles that contain them. The Windows downloads on GitHub are generic and require local connection configuration. See [ROADMAP.md](../ROADMAP.md) and the linked project before starting new work.

## Automated smoke check

Run `python3 tests/smoke.py --host YOUR_VPN_IP --port 7452 --resize` against a dedicated GNOME test container after creating the key. It rejects a bad token, verifies lossless coverage at the initial and resized dimensions, validates RGB run lengths, and checks profile negotiation. The test temporarily occupies the only viewer slot; use a separate test instance and alternate `RGB_PORT` when the desktop is in use. It does not establish Windows GPU behavior or end-to-end latency.

## Repository publication checkpoint

The standalone Docker build completed from the checked-in source and vendored archive. The isolated GNOME smoke test rejected incorrect credentials, received complete 1920×992 and 1600×900 frames during live resizing, returned to 1920×992, and confirmed the Efficient profile. The packaged Windows executable was also launched under Wine with a temporary independently generated key and configurable server.txt; it authenticated, connected to GNOME and rendered a nonblank desktop. No deployed credentials or server IP are included in Git or the prerelease.

The project starts with 10 closed implementation milestones and 21 open roadmap tasks, each assigned a P0–P3 priority. Start at the live GitHub Project and the P0 physical Windows image quality, video and reliability checks.

## Network and encoder adjustment (Jan 1, 2027)

The server backs off after sustained send-queue or RTT pressure, or repeated retransmissions, instead of treating one retransmission and the recent delivery rate as available bandwidth. Recovery no longer requires traffic to reach the current target, and low-bitrate frame pacing is limited to recent congestion. The video send-queue skip threshold is 512 KiB. AVC and HEVC encoders restart on substantial bitrate changes with fixed per-instance VBV settings and a buffer of one quarter of the target rate; the packet protocol is unchanged.

`tests/network-control.c` exercises transient and sustained pressure and recovery.

## DCV-inspired pipeline (Jan 1, 2027)

Inspired by NICE DCV behavior (not proprietary code): `encoder-tuner.h` keeps H.264 under motion longer (hysteresis), `tile-diff.h` speeds region compares, H.264 runs on a worker thread, and each encoded frame is followed by its own present marker so the Windows viewer paints it. Capture signals a condition variable instead of a fixed 3 ms poll. Dmabuf stays off unless `RGB_DMABUF` is set. Live video uses the x264 `ultrafast` preset, and the TCP send buffer is 512 KiB. Rebuild `rgbdesk:server` / `rgbdesk:gnome` and recreate containers. Windows-vs-DCV playback is still the acceptance test.

Audio capture no longer writes the socket directly. The capture thread queues up to 32 PCM packets of 20 ms each, and a sender thread transmits them, so a blocked video send cannot stall the PulseAudio read. The Windows client plays through 24 waveOut buffers, about 480 ms, and drops a chunk only when every buffer is still queued. The old 120 ms lateness check and 100 ms video-ahead check are removed because clock drift made them discard sustained playback after about a minute.

## Desktop timezone (Jan 1, 2027)

`launch.sh` reads the host timezone from `timedatectl`, then `/etc/timezone`, and uses `Asia/Kolkata` when neither is available. It passes that value as `TZ` when it creates `rgbdesk-sway` and `rgbdesk-gnome`. `DESKTOP_TZ` selects a different zone.

The GNOME entrypoint runs as root. When `TZ` names a zone under `/usr/share/zoneinfo`, it points `/etc/localtime` at that zone and writes `/etc/timezone`. Sway receives the same `TZ` environment variable from the launcher.

Rebuild the GNOME image after an entrypoint change, then remove and relaunch the containers. `launch.sh` starts an existing named container with its saved environment, so a container created before this change keeps its earlier timezone until it is recreated. Home volumes are kept.

On 2027-01-01 the GNOME container clock was UTC while the host was Asia/Kolkata. Firefox on that desktop showed YouTube's player message “Something went wrong. Refresh or try again later.” After both containers were recreated with `TZ=Asia/Kolkata`, the container clock and Firefox environment reported that zone, and video `Dwm88556Goo` played past one minute with continuous monitor audio. The container still has no `/dev/dri`, so software rendering remains a separate cost during motion.

## GNOME mouse wheel (Jan 1, 2027)

The Windows viewer sends smooth wheel deltas as packet type 12 and ends the gesture with type 13. The GNOME server passes those deltas to Mutter RemoteDesktop. The earlier path called `NotifyPointerAxis` with flags `0`, which Mutter treats as touchpad scroll, and it never finished the gesture. Wheel-source axis events still did not move Firefox on this headless session.

`native/patch-wheel.py` now leaves GNOME portal deltas unscaled and finishes the portal gesture when smooth scrolling ends. Sway still divides smooth deltas by 4. `native/patch-gnome.py` sends Mutter `NotifyPointerAxisDiscrete` steps, one step per 10 pixels, with vertical axis `0`. Positive steps scroll down. It also records the last absolute pointer position. Headless Mutter drops a wheel event until pointer focus is bound, and one absolute warp does not bind that focus. Before the first wheel of a session, the server moves 80 pixels toward the upper left, waits 60 ms, returns to the saved point, and waits 60 ms again.

The live check used `file:///home/tester/rgb-scroll-test.html` on the GNOME desktop at 2560×1440. After the updated server was installed and the container was restarted, the first wheel-down of a new viewer connection moved the page from row 1 to row 23. Wheel-up returned it to row 1. The same-connection frame and a fresh connection both showed the new rows. This was a host-side protocol check, not a physical Windows acceptance test. Rebuild `rgbdesk:server` and `rgbdesk:gnome` to ship the binary. Restarting an old container does not replace `/usr/local/bin/rgbdesk` by itself.
