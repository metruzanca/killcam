# 0001: Blood rewrite with Unix-socket IPC

## Context

Killcam replaces the Rust Outtakes workspace while keeping existing clips, sidecars, config, secrets, and share layout usable. The Rust app split a D-Bus daemon from an egui/GStreamer UI. Blood has first-class HTTP, JSON, process, task, and UI libraries, but no D-Bus RPC binding.

## Decision

Write the application in Blood as one package with namespace-separated layers: `killcam.core`, `killcam.platform`, `killcam.rpc`, `killcam.daemon`, and `killcam.cli`. Keep the on-disk formats and paths unchanged. Replace the D-Bus RPC surface with newline-delimited JSON over a Unix socket under `$XDG_RUNTIME_DIR/killcam/daemon.sock`, owned by the daemon and reachable through `killcamctl`.

The daemon is a single-threaded coordinator: it accepts one request per connection and polls the recorder pid, evdev hotkeys, and background worker children. Save, upload, and trim media jobs run in detached `killcamd` workers queued by the daemon (see 0003). GSR is started detached with its own process group and stopped by pid. S3 uploads sign requests with SigV4 in pure Blood and use `pkg/http` for transport.

Small native shims remain allowed for desktop integration (tray through libdbus, video playback through GStreamer/FFmpeg) but are not required by the headless daemon.

## Consequences

- The headless daemon and CLI build and test with only Blood, Clang, and the existing host media tools.
- Existing libraries, sidecars, and configs need no migration.
- Long-running media work and recorder stop/restart transitions run outside the request loop so status polling and the UI stay responsive.
- The old D-Bus API is intentionally not preserved.
