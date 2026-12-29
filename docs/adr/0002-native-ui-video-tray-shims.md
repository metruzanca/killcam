# 0002: Vendored UI, GStreamer video shim, and libdbus tray shim

## Context

Blood's fetched external `allow_ffi` packages are confined to their cache root for C system headers, which breaks building `ui` on NixOS where system headers live under `/nix/store`. The remaining desktop features also need video decoding into `pkg/ui` images and a StatusNotifierItem tray.

## Decision

Vendor Blood's `pkg/ui` release snapshot and its pure dependencies into `third_party/` as workspace members, with WebGPU headers in `third_party/ui/linux/third_party/webgpu/`. The Nix shell provides Clang, wgpu-native, dbus and GStreamer development files and wraps `BLOOD_CC` with their include and library paths.

Video playback uses a small C shim (`native/video.c`) over `playbin` and an `appsink` capped to one dropped RGBA frame. Blood polls frames into a reusable buffer and uploads them with `ui.Window.replace_image`. Playback controls are synchronous calls into GStreamer, and a 33 ms UI timer drives polling while the window is open.

The tray uses a libdbus C shim (`native/tray.c`) that owns the StatusNotifierItem object, its properties, and a dbusmenu layout with Open, Save clip now, and Quit actions. The daemon polls the shim every loop iteration; a missing session bus or watcher leaves the tray inactive without failing the daemon.

`share-proxy` is a separate Blood package using `pkg/http`. It signs S3 GET/HEAD URLs with SigV4, validates keys and optional prefixes, forwards Range headers, and returns buffered upstream bodies.

## Consequences

- Desktop builds require `nix-shell` for headers and libraries; the headless daemon and CLI still run without a display or session bus.
- The UI has only a small native shim surface; all state, RPC and layout stay in Blood.
- `share-proxy` is limited to buffers up to `PROXY_MAX_BYTES`; streaming can replace it behind the same routes later.
