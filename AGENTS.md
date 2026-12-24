# RGBDesk development handoff

Start with README.md, ROADMAP.md, docs/DEVELOPMENT.md and docs/PROTOCOL.md. The [GitHub Project](https://github.com/users/z10-arch/projects/2) contains work status, priorities and individual acceptance criteria. Consult the relevant issue before changing a feature.

The first prerelease is v0.1.0, with a generic Windows x64 portable ZIP in Releases. The current highest-priority work is physical Windows verification of pixel fidelity, 60 FPS video, latency, GPU color conversion and network recovery.

- Keep source and roadmap updated together. Distinguish implementation from actual hardware/performance verification.
- Preserve the existing protocol behavior for older negotiated clients when adding features.
- Use an isolated Docker desktop and an alternate RGB_PORT for tests when the primary session is being used.
- Build with sh build-all.sh, or sh native/build.sh for the Windows viewer. Run tests/smoke.py against a dedicated GNOME container with --resize. Verify Windows-specific changes on a physical Windows PC where possible.
- Never commit access.key, .key, server.txt, environment credentials, private endpoints or ZIPs containing them.
- Keep the pinned upstream source archive and AGPL license/attribution available. The Docker builds apply local source patches.
- Avoid treating nominal FPS, successful compilation or GPU capability requests as measured performance.

<!-- codebase-memory-mcp:start -->
For structural codebase exploration, use the installed codebase-memory skill.
<!-- codebase-memory-mcp:end -->
