# Killcam

Instant-replay game clipping for Linux, rewritten in [Blood](https://github.com/anomalyco/blood). Press **F9** while playing to save the last 30 seconds. The daemon keeps `gpu-screen-recorder` running in a 2 minute replay buffer and finalizes each clip with `ffmpeg`.

This repository replaces the Rust Outtakes implementation. On-disk formats, existing file names, and default paths stay compatible so existing clips and settings keep working.

## Status

Ported and tested in Blood:

- `killcamd` daemon with Unix-socket JSON IPC, auto-restarting recorder supervision, background clip saves, trims, and uploads, game tag detection, `ffprobe` metadata, exact trims with NVENC then libx264 fallback, derived Mix track, thumbnails, versions, restore, delete, reveal, settings, S3 SigV4 signing and upload, sound chime, evdev hotkey polling, autostart file, and audio device/stream listing.
- `killcamctl` CLI for every daemon method.
- Core domain modules with parity tests: config and secrets, sidecar library, clip naming and timestamps, tags, game list, audio track builder, ffmpeg arguments, share presets, S3 SigV4.
- Native `pkg/ui` window (`killcam`) with a thumbnail clip grid, in-app clip modal, metadata and tag editing, always-visible draggable trim handles, versions and restore, share/upload status, delete confirmations, grouped settings cards, live 500 ms polling, and a draggable topbar that moves the window under X11 and Wayland.
- Native UI and daemon build in the Nix shell with a vendored `pkg/ui` snapshot and `wgpu-native`.
- `share-proxy`: Blood HTTP service with SigV4 presigned GET/HEAD, Range forwarding, key validation, and prefix restriction. Responses are buffered up to `PROXY_MAX_BYTES` (default 512 MiB).
- Embedded GStreamer video playback in the clip modal with Play/Pause, replay from the start after reaching the end, draggable seek and trim timeline, position display, and automatic reload when the active clip version changes.
- Per-source audio mutes are saved on the clip sidecar, reflected in the preview, and applied when encoding uploads. Change the mutes locally, then delete and re-upload to regenerate the shared copy.
- Uploads run in a background queue so encoding and network work do not block the UI or video preview. Renaming a clip renames its local version files, and uploaded object names include the title plus creation epoch. Upload completion appears as a bottom-left toast with a Copy link action and progress bar that pauses on hover, and S3 settings can auto-copy the link to the clipboard after upload.
- Recording can be toggled from a switch in the top bar next to the recording status; stopping asks for confirmation, shows a toast, and leaves the replay buffer off until recording is started again. Clip title or game edits and settings auto-save after a short pause.
- Stop/restart recorder transitions and trim encoding run outside the UI request path so the window, preview, and audio keep responding while work completes.
- Bare StatusNotifierItem tray icon with Open Killcam, Save clip now, Quit, live tooltip status, and a red icon while clips are saving. The tray owns app lifetime: closing the window keeps recording, reopening from the tray shows it again, and Quit closes both daemon and window.

Known simplifications: `share-proxy` buffers upstream responses instead of streaming them.

## Build and run

Enter the development shell first (keeps Clang, wgpu-native, GStreamer, ffmpeg and fonts consistent):

```sh
nix-shell
mise check             # text checks, blood check and blood test
mise build             # bin/killcam, bin/killcamctl, bin/killcamd and bin/share-proxy
mise smoke             # fake GSR + real ffmpeg end-to-end daemon smoke test
mise verify            # check, build, and smoke test
mise run install-hooks # enable the repo pre-commit check hook
```

The host needs `gpu-screen-recorder` and `gsr-cli` (gpu-screen-recorder 6.1.x), plus `ffmpeg`, `ffprobe`, and `pw-play`. Your user must be in the `input` group for `/dev/input/event*` hotkeys unless you bind the hotkey outside the daemon.

```sh
bin/killcamd &
bin/killcam &
bin/killcamctl status
bin/killcamctl save
bin/killcamctl stop-recording
bin/killcamctl start-recording
bin/killcamctl list
bin/killcamctl trim <id> 0.5 8.0
bin/killcamctl update <id> "Title" "Game" "tag1, tag2"
bin/killcamctl mute <id> "Mic, Discord"
bin/killcamctl restore <id> Outtakes_..._v2.mp4
bin/killcamctl share <id> good
bin/killcamctl delete <id>
bin/killcamctl settings
```

## Paths

Default paths match Outtakes:

- Config: `~/.config/outtakes/config.json`
- Secrets: `~/.config/outtakes/secrets.json` (mode 0600)
- Cache and thumbnails: `~/.cache/outtakes`
- Clips and share copies: `~/Videos/Outtakes`
- Daemon socket: `$XDG_RUNTIME_DIR/killcam/daemon.sock`, or `~/.local/share/outtakes/daemon.sock` when no runtime directory exists
- Recorder log: `~/.local/share/outtakes/recorder.log`

Sidecars use the existing `ClipMeta` schema, including `shares` records and `_vN.mp4` versions. Existing clips keep their file names; new clips and renamed clips use a filesystem-safe stem derived from their title.

## Layout

- `packages/killcam/core/`: config, library, media commands, upload signing, audio tracks, games, timestamps, keys
- `packages/killcam/platform/`: recorder process management, evdev hotkeys, chime, audio/stream queries, autostart, S3 transport
- `packages/killcam/rpc/`: JSON line protocol and client over `std.sys.Unix`
- `packages/killcam/daemon/`: `killcamd`
- `packages/killcam/cli/`: `killcamctl`
- `packages/killcam/ui/`: `killcam` native `pkg/ui` app
- `packages/share-proxy/`: Blood S3 share proxy service
- `packages/killcam/native/`: libdbus tray shim and GStreamer video player shim
- `third_party/`: vendored Blood `ui` (and its dependencies) plus WebGPU headers for native builds
- `shell.nix`: Nix development shell
- `scripts/smoke-daemon.sh`: end-to-end daemon test
- `docs/adr/`: design decisions

See `GLOSSARY.md` for vocabulary. Credits: the bundled game list and chime come from Outtakes; `gpu-screen-recorder` is by dec05eba.


## Flatpak

```sh
nix-shell
mise run deploy-flatpak
```

`deploy-flatpak` rebuilds and installs the Flatpak, restarts the app, and prints the daemon status. Use `mise run build-flatpak` to build and install without launching it.
