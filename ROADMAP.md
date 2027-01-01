# Roadmap

The goal is a responsive native remote desktop with 1:1 desktop text rendering and smooth video, comparable in user experience to the owner's NICE DCV setup. The current implementation is a proof of concept. GitHub issues and the linked project are the source of truth for task state.

[Open the live GitHub Project](https://github.com/users/z10-arch/projects/2) to see individual work items, priorities, and completion status.

## Completed implementation milestones

- [x] Native Windows client, Linux server, private VPN access, authentication and session input
- [x] Headless Sway desktop, Firefox, file manager, terminal, audio and display tools
- [x] Native GNOME capture and remote input, including GNOME desktop apps
- [x] Lossless PNG/RGB regions, full-frame desktop restoration after video, pixel-exact rendering
- [x] Adaptive client viewport matching with dynamic GNOME resize
- [x] H.264 and optional HEVC encoding, Windows Media Foundation decoding and fallback
- [x] D3D11 hardware decoder integration, GPU color conversion and Direct2D/DXGI presentation
- [x] Network feedback, adaptive pacing, seek keyframe requests and frame boundaries
- [x] Auto, Extreme, Balanced, Efficient profiles; FPS, bitrate and decoder status
- [x] Smooth scroll and selectable speed, stereo audio, automatic reconnection
- [x] Reproducible build entry point, package without private keys or fixed host IP

Completed means code was implemented and the stated controlled tests passed. It does not imply that all hardware, networks or workloads have been validated.

## P0 — Critical verification and performance

- [ ] Verify exact text crispness at 100%, 125%, 150% Windows DPI and varying viewport sizes against the same source screenshots
- [ ] Measure sustained 60 FPS, frame latency, drops and GPU use on physical Windows hardware; test video seeking and rapid scrolling
- [ ] Profile decode, color conversion, capture, encode, GPU presentation and network stalls; tune bottlenecks
- [ ] Measure TCP network adaptation under controlled RTT, loss, jitter and throughput; improve feedback and pacing
- [ ] Harden reconnect, resize, invalid inputs, decoder and device-loss recovery; verify long sessions

## P1 — Optimization and reliability

- [ ] Verify optional HEVC hardware decoder availability, GPU output, fallback and bitrate-quality tradeoff
- [ ] Measure A/V latency and lip sync using a timestamped flash/beep test, tune audio buffering and clock drift
- [ ] Benchmark PNG/RGB run compression; choose bounded efficient lossless encodings per region
- [ ] Test GNOME headless startup, virtual monitor lifecycle and reconnect across repeated sessions; verify mouse, scroll, scaling, apps and desktop persistence
- [ ] Add automated stream conformance and regression tests, including decoder transitions and malformed packets

## P2 — User-facing features

- [ ] Bidirectional text and image clipboard synchronization with clipboard ownership and size limits
- [ ] Bidirectional file transfer with progress, cancellation, validation and safe file destinations
- [ ] Multi-monitor support and display selection
- [ ] Dynamic resize for Sway (GNOME dynamic resize is implemented)
- [ ] Fullscreen toolbar and richer connection diagnostics
- [ ] Persistent client preferences for profile, scroll speed, scaling, codec and server list

## P3 — Distribution and management

- [ ] Windows installer and signed releases
- [ ] Connection manager with multiple hosts and local credential storage
- [ ] Safe automatic client updates with signed manifests and rollback
- [ ] Reproducible release CI for Linux and Windows, published checksums and versioned protocol
- [ ] Production authentication, explicit security model and documented deployment hardening

## Acceptance guidelines

Each implementation issue should define its user-visible behavior and a repeatable test. Keep working Sway and GNOME configurations independently testable. Record performance results with the machine, viewport, codec, profile, network conditions, duration and actual observed metrics.

## Experimental Rust viewer

- [ ] Windows Rust viewer: protocol serialization, packet bounds checks, profile mapping, RGB RLE decoding, and key mapping have Linux unit tests in `native-rs/`. This is a protocol library only; networking, the Windows UI, media decoding, rendering, audio, and an executable are not yet implemented. No Windows build or physical hardware verification has been performed.

The Jan 2027 network controller and encoder adjustment has controller regression coverage and a dedicated GNOME resize smoke test; physical Windows playback and controlled congestion/recovery measurement remain open.

The Jan 2027 desktop timezone change sets container `TZ` from the host and, on GNOME, updates `/etc/localtime`. Recreate the containers to apply it. After that recreation, one GNOME Firefox YouTube video played past one minute on the host desktop. Sustained playback on physical Windows remains an open P0 check.
