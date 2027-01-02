# RGBDesk

Experimental native remote desktop for Windows clients and Linux Wayland hosts, designed to approach NICE DCV's desktop clarity and playback responsiveness. It grew out of a TailRemote Docker evaluation and now has a distinct native wire protocol and viewer. This is an independent project, unaffiliated with Amazon DCV or TailRemote.

The current milestone includes lossless RGB desktop updates, GPU video decode and presentation, adaptive streaming, and a GNOME desktop that follows the Windows client viewport. It has been tested in Docker, with the Windows executable under Wine, and interactively by the project owner on Windows. It remains an experimental remote desktop, and full production readiness has not been established.

[Latest Windows release](https://github.com/z10-arch/RGBDesk/releases/latest) · [GitHub Project roadmap](https://github.com/users/z10-arch/projects/2) · [Issues](https://github.com/z10-arch/RGBDesk/issues)

## Quick start

Requirements:

- Linux x86-64 host with Docker, OpenSSL and Python 3.
- A private routed VPN connection between the host and Windows PC (Tailscale was used in development).
- Windows x64 with Direct3D 11 and Media Foundation for the native viewer. HEVC requires a compatible installed decoder.
- The Docker images contain their own Wayland desktop, apps, PipeWire and media dependencies. The host does not need to install a desktop.

On the Linux server, from the repository root:

```sh
sh build-all.sh
sh launch.sh both
```

If your server VPN is not Tailscale, supply its IPv4 address explicitly:

```sh
TR_VPN_IP=100.64.0.1 sh launch.sh both
```

Replace the example address. The launcher creates a random 128-bit access key and writes local client configuration into `dist/`. It creates persistent named desktop home volumes. Existing named containers are started with their saved configuration. To change server address, key, or timezone, recreate the corresponding container using its volume.

`launch.sh` sets `TZ` on each new container from the host timezone. `DESKTOP_TZ` overrides that choice. When the host zone cannot be read, the launcher uses `Asia/Kolkata`. The GNOME entrypoint also points `/etc/localtime` at that zone. Rebuild `rgbdesk:gnome` after an entrypoint change, then recreate the containers:

```sh
docker build -f native/Dockerfile.gnome -t rgbdesk:gnome native
docker rm -f rgbdesk-gnome rgbdesk-sway
sh launch.sh both
```

Home volumes keep desktop files across recreation. On 2027-01-01 the GNOME desktop clock was UTC while the host was `Asia/Kolkata`, and YouTube in Firefox stopped with “Something went wrong. Refresh or try again later.” After the containers were recreated on the host timezone, the tested video played past one minute.

GNOME mouse-wheel scrolling is fixed in the server binary. Rebuild `rgbdesk:server` and `rgbdesk:gnome` after this change. `docker restart` keeps the previous binary unless the new `/usr/local/bin/rgbdesk` is installed in the existing container. Recreating the container picks up the rebuilt image and drops packages installed only inside the old container.

Download the current Windows clients from the repository [`binary`](binary/) folder: [RGBDesk-GNOME.exe](https://github.com/z10-arch/RGBDesk/raw/main/binary/RGBDesk-GNOME.exe) and [RGBDesk.exe](https://github.com/z10-arch/RGBDesk/raw/main/binary/RGBDesk.exe). You can also copy `dist/RGBDesk.exe` and `dist/RGBDesk-GNOME.exe` after a local build, or use the [latest GitHub release](https://github.com/z10-arch/RGBDesk/releases/latest). Keep your own `access.key` private. The published binaries carry no connection credentials.

Start the client. The connection window asks for the instance IP address or host name, the same way a Windows Remote Desktop or NICE DCV client asks for the computer. Choose **Connect**, then enter the 32-character access key and choose **Login**. **Show Options** sets the port, GNOME or Sway desktop, fullscreen, pixel scaling, lossless RGB, streaming profile, scroll speed, and HEVC. A `server.txt` or `access.key` beside the executable fills those fields. The key is saved on the PC only when **Remember this access key** is checked.

- **RGBDesk.exe** opens on the adaptive Sway session, TCP 7451.
- **RGBDesk-GNOME.exe** opens on GNOME, TCP 7452. Its virtual monitor tracks the actual drawable client viewport at login and resizes during a session.
- The computer field accepts an IP address, a host name, or `address:port`.
- Run `sh launch.sh sway` or `sh launch.sh gnome` to start only one desktop.
- `docker stop rgbdesk-sway rgbdesk-gnome` stops both desktops. Restart with the launcher. The home volumes retain desktop files.
- The legacy browser prototype may be built separately from the included Dockerfiles. See [development notes](docs/DEVELOPMENT.md).

The protocol relies on the VPN for transport confidentiality. Bind the service to the private VPN IP and distribute the access key privately. This version intentionally has one authenticated viewer per desktop. No public Internet listener, updater or managed multi-user security model is provided.

## Viewer controls

| Shortcut | Function |
|---|---|
| F6 | Slow, normal or fast scrolling |
| F7 | Auto, Extreme, Balanced or Efficient streaming |
| F8 | Toggle HEVC if a decoder is available |
| F9 | Toggle desktop quality behavior |
| F10 | Toggle pixel scaling |
| F11 | Fullscreen |
| Alt+F4 | Close the client |

After login the session opens fullscreen, like Windows Remote Desktop. A small connection bar at the top shows the computer name. Drag the bar left or right, and drag either side to change its width. **Pin** keeps that bar visible. **Release** hides it so the desktop uses the full screen. Move the pointer to the top edge to show the bar again. Ctrl+Alt+Home also shows the bar. Ctrl+Alt+Break switches between fullscreen and a window. The bar can also minimize, restore the window, or close the session.

The title-bar system menu exposes streaming and scroll settings. The title shows the current profile, resolution, decoded video FPS, received Mbps and GPU decoder/color-conversion state. For native text clarity, use GNOME viewport matching. Stationary desktop regions are transmitted losslessly.

| Profile | Target FPS | Bitrate ceiling |
|---|---:|---:|
| Extreme | 60 | 24 Mbps |
| Balanced | 45 | 12 Mbps |
| Efficient | 30 | 5 Mbps |
| Auto | Motion-aware | Adaptive |

Caps and rates are targets. Actual frame rates and network throughput depend on capture, software encoding, network conditions and Windows decoding. Auto idles in Efficient, uses Balanced for interaction, and requests Extreme during sustained motion.

## Development status

| Area | Status and evidence |
|---|---|
| Native Windows C++ viewer and Linux C server | Built, connected, and exercised on the owner's PC and under Wine |
| Direct3D 11 / Direct2D hardware rendering | Implemented, CPU fallback |
| H.264 | Software Linux x264 encoder, Windows Media Foundation decoder. Owner confirmed GPU decoding |
| HEVC | Linux x265 stream decoded in FFmpeg tests; hardware HEVC path on Windows needs verification |
| GPU color conversion | D3D11 video processor and shared-device DXGI presentation; Windows hardware verification still needed |
| Network adaptation | Throttled ~2 Mbps test reduced target from 8 Mbps to 1.5 Mbps and pacing to ~30 FPS |
| Lossless desktop | PNG and RGB runs with region-based changes, full desktop restore after video |
| Native pixel mapping | Controlled 1280×1024 fullscreen Wine comparison matched all 1,259,520 pixels below top 40 rows |
| GNOME | Native Mutter ScreenCast and RemoteDesktop, virtual monitor sized via PipeWire, headless launch and terminal input verified |
| Viewport changes | Tested 1920×992, 1920×1080 and 1600×900 in one session, with a complete frame for every size |
| Sway | Headless adaptive resolution at login, mouse, keyboard and wheel input |
| Smooth scroll | Sway keeps the earlier three-detent Firefox result of about 108 px. On 2027-01-01 the GNOME server sent Mutter wheel clicks and bound pointer focus before the first wheel. A live Firefox row page moved from row 1 to row 23 on wheel-down and back to row 1 on wheel-up |
| Profiles | Manual profile negotiation and automatic Efficient → Balanced → Extreme tested |
| Reconnection | Viewer reconnected after terminating its connection worker under Wine |
| Audio | 48 kHz stereo PCM with a capture queue and a 480 ms client playout buffer; measured lip sync remains pending |
| Desktop timezone | New containers use the host timezone. One GNOME Firefox YouTube video played past one minute after recreation on `Asia/Kolkata` |

The roadmap, exact limitations, build history and protocol are documented in [ROADMAP.md](ROADMAP.md), [development notes](docs/DEVELOPMENT.md), and [protocol](docs/PROTOCOL.md). The linked GitHub Project tracks prioritized work and verification.

## Source and licensing

The Linux implementation is derived from **TailRemote v2.4.0**, [LewisOrton/tailremote](https://github.com/LewisOrton/tailremote/tree/v2.4.0), distributed under the GNU Affero General Public License v3. The exact upstream source archive, checksum, upstream third-party notices, and local build-time patches are included, along with the native client and server source. See [LICENSE](LICENSE) and [vendor notices](vendor/TAILREMOTE-THIRD-PARTY-LICENSES.md). No DCV software or proprietary implementation is included.
