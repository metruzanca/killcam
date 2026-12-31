# Killcam

<img width="1180" height="760" alt="Screenshot From 2026-12-31 00-55-15" src="https://github.com/user-attachments/assets/3aee8935-e1eb-4f4f-94f7-52a51f2b4bfc" />
<img width="1180" height="760" alt="Screenshot From 2026-12-31 00-55-27" src="https://github.com/user-attachments/assets/09dcc22f-eabb-43cc-84f8-78852b5effb8" />


Instant-replay game clipping for Linux, rewritten in [Blood](https://github.com/anomalyco/blood). Press **F9** while playing to save the last 30 seconds. The daemon keeps `gpu-screen-recorder` running in a 2 minute replay buffer and finalizes each clip with `ffmpeg`.

This repository replaces the Rust Outtakes implementation. On-disk formats, existing file names, and default paths stay compatible so existing clips and settings keep working. Existing public share links on `outtakes.zanca.dev` also keep working.

## Status

Ported and tested in Blood:

- `killcamd` daemon with Unix-socket JSON IPC, auto-restarting recorder supervision, background clip saves, trims, and uploads, game tag detection, `ffprobe` metadata, exact trims with NVENC then libx264 fallback, derived Mix track, thumbnails, versions, restore, delete, reveal, settings, S3 SigV4 signing and upload, sound chime, evdev hotkey polling, autostart file, and audio device/stream listing.
- `killcamctl` CLI for every daemon method.
- Core domain modules with parity tests: config and secrets, sidecar library, clip naming and timestamps, tags, game list, audio track builder, ffmpeg arguments, share presets, S3 SigV4.
- Native `pkg/ui` window (`killcam`) with a thumbnail clip grid, in-app clip modal, metadata and tag editing, always-visible draggable trim handles, versions and restore, share/upload status, delete confirmations, grouped settings cards, live 500 ms polling, and a draggable topbar that moves the window under X11 and Wayland.
- Native UI and daemon build in the Nix shell with a vendored `pkg/ui` snapshot and `wgpu-native`.
- `share-proxy`: Blood HTTP service with SigV4 presigned GET/HEAD, Range forwarding, key validation, prefix restriction, and streamed upstream responses. GET `/healthz` returns `ok`. See `packages/share-proxy/README.md`.
- Embedded GStreamer video playback in the clip modal with Play/Pause, replay from the start after reaching the end, draggable seek and trim timeline, position display, and automatic reload when the active clip version changes.
- Per-source audio mutes are saved on the clip sidecar, reflected in the preview, and applied when encoding uploads. Change the mutes locally, then delete and re-upload to regenerate the shared copy.
- Uploads run in a background queue so encoding and network work do not block the UI or video preview. Renaming a clip renames its local version files, and uploaded object names include the title plus creation epoch. Upload completion appears as a bottom-left toast with a Copy link action and progress bar that pauses on hover, and S3 settings can auto-copy the link to the clipboard after upload.
- Recording can be toggled from a switch in the top bar next to the recording status; stopping asks for confirmation, shows a toast, and leaves the replay buffer off until recording is started again. Clip title or game edits and settings auto-save after a short pause.
- Stop/restart recorder transitions and trim encoding run outside the UI request path so the window, preview, and audio keep responding while work completes.
- Bare StatusNotifierItem tray icon with Open Killcam, Save clip now, Quit, live tooltip status, and a red icon while clips are saving. `killcamd` is the single source of truth for the tray, window, `gpu-screen-recorder`, and background workers. Launching the app again presents the existing window or asks the running daemon to open one. Closing the window keeps the tray and recording running; Quit stops all processes.

## Install

Killcam needs host `gpu-screen-recorder` and `gsr-cli` (gpu-screen-recorder 6.1.x), plus `ffmpeg`, `ffprobe`, and `pw-play`. Your user must be in the `input` group for `/dev/input/event*` hotkeys unless you bind the hotkey outside the daemon.

### NixOS

```sh
nix run github:metruzanca/killcam
```

Or add the flake package:

```nix
inputs.killcam.url = "github:metruzanca/killcam";
# packages = [ killcam.packages.${system}.default ];
```

### Flatpak

```sh
flatpak remote-add --if-not-exists --user killcam https://metruzanca.github.io/killcam/io.github.metruzanca.Killcam.flatpakrepo
flatpak install --user killcam io.github.metruzanca.Killcam
```

The Flatpak bundles Killcam and its daemon. It calls host `gpu-screen-recorder`, `gsr-cli`, `ffmpeg`, `ffprobe` and `pw-play` through `flatpak-spawn --host`. The host needs those tools installed (on NixOS, enable gpu-screen-recorder, ffmpeg and pipewire in your configuration).

### From source

```sh
nix-shell
mise build
```

Run the app through the daemon. This starts the tray, the recorder, and the window:

```sh
bin/killcamd
```

Use `bin/killcamd --background` for tray and recording without opening the window, which is also what autostart uses. `killcam` is the UI child launched and re-launched by the daemon; the Flatpak and desktop entries invoke `killcamd` directly.

## Migrating from Outtakes

Native, Nix, and source installs reuse the existing Outtakes paths, so existing clips, config, secrets, and share settings are picked up without copying:

- Config: `~/.config/outtakes/config.json`
- Secrets: `~/.config/outtakes/secrets.json`
- Cache: `~/.cache/outtakes`
- Clips: `~/Videos/Outtakes`

The Flatpak runs in its own sandbox. Clips in `~/Videos/Outtakes` are still found because home is shared, but the old Flatpak config and secrets live in the Outtakes sandbox. Copy them once before starting Killcam:

```sh
old="$HOME/.var/app/io.github.metruzanca.Outtakes"
new="$HOME/.var/app/io.github.metruzanca.Killcam"
mkdir -p "$new/config/outtakes" "$new/cache/outtakes" "$new/data/outtakes"
cp -a "$old/config/outtakes/." "$new/config/outtakes/"
cp -a "$old/cache/outtakes/." "$new/cache/outtakes/" 2>/dev/null || true
cp -a "$old/data/outtakes/." "$new/data/outtakes/" 2>/dev/null || true
```

Then start Killcam. If the old Outtakes Flatpak is still installed, its autostart entry can keep launching the old app, so uninstall it after verifying Killcam:

```sh
flatpak uninstall --user io.github.metruzanca.Outtakes
```

## Usage

- **F9** saves a clip. The hotkey is read directly from `/dev/input/event*`, so your user must be in the `input` group. Configure another key in Settings.
- **Tray icon.** The white tray icon shows recording is healthy; its tooltip and menu show whether the recorder is starting, saving, or in error. Menu items: Open Killcam, Save clip now, Quit. Quit stops `gpu-screen-recorder` and the window before the daemon exits.
- **Window close.** Closing the window exits only the UI. The tray daemon and recording keep running. Opening Killcam again or clicking the tray icon brings the window back. Quit from the tray stops everything. If no tray is available, closing the window also quits the daemon so nothing is left recording without a visible indicator.
- **Main window.** A thumbnail clip grid with search. Open a clip for metadata and tag editing, video playback, trim handles, versions and restore, share status, and delete.

CLI examples:

```sh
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

### Audio roles

- **Mic**: default input or a pinned audio device.
- **Game**: all application audio except the exclusion list. Edit exclusions as comma separated PipeWire app names.
- **Discord**: `app:<discord app name>`, default `discord`.
- **Extra app tracks**: `Name=app; Name2=app2` adds explicit app tracks.
- **Mix**: track 1 of every saved clip is generated by `ffmpeg` from all selected source tracks. The individual tracks follow it in the MP4.

### Share settings

Configure in Settings:

- Endpoint URL (for example `https://s3.example.com` or an R2 endpoint)
- Path-style URLs (on by default; turn off for buckets that use virtual-hosted-style URLs, such as newer Railway Storage Buckets)
- Region (default `us-east-1`)
- Bucket and path prefix
- Public base URL, for example `https://media.example.com` or the existing `https://outtakes.zanca.dev`
- Access key and secret key (stored in `~/.config/outtakes/secrets.json`, mode `0600`)

Uploads use S3 requests signed with AWS Signature Version 4, in path-style or virtual-hosted-style form. The object key is derived from the clip title and preset. For a private bucket, point the public base URL at the share proxy (see `packages/share-proxy/README.md`). The proxy streams the video response so direct links play in browsers and Discord can embed them.

## Paths

Default paths match Outtakes:

- Config: `~/.config/outtakes/config.json`
- Secrets: `~/.config/outtakes/secrets.json` (mode 0600)
- Cache and thumbnails: `~/.cache/outtakes`
- Clips and share copies: `~/Videos/Outtakes`
- Daemon socket: `$XDG_RUNTIME_DIR/killcam/daemon.sock`, or `~/.local/share/outtakes/daemon.sock` when no runtime directory exists
- Recorder log: `~/.local/share/outtakes/recorder.log`

Inside the Flatpak these follow `~/.var/app/io.github.metruzanca.Killcam`, except clips in `~/Videos/Outtakes` which map to your home folder.

Sidecars use the existing `ClipMeta` schema, including `shares` records and `_vN.mp4` versions. Existing clips keep their file names; new clips and renamed clips use a filesystem-safe stem derived from their title.

## Layout

- `packages/killcam/core/`: config, library, media commands, upload signing, audio tracks, games, timestamps, keys
- `packages/killcam/platform/`: recorder process management, evdev hotkeys, chime, audio/stream queries, autostart, S3 transport
- `packages/killcam/rpc/`: JSON line protocol and client over `std.sys.Unix`
- `packages/killcam/daemon/`: `killcamd`
- `packages/killcam/cli/`: `killcamctl`
- `packages/killcam/ui/`: `killcam` native `pkg/ui` app
- `packages/share-proxy/`: Blood S3 share proxy service and container packaging
- `packages/killcam/native/`: libdbus tray shim and GStreamer video player shim
- `third_party/`: vendored Blood `ui` (and its dependencies) plus WebGPU headers for native builds
- `flake.nix`, `nix/package.nix`: Nix package and development shell
- `scripts/smoke-daemon.sh`: end-to-end daemon test
- `scripts/stage-flatpak.sh`: Flatpak build input staging
- `docs/adr/`: design decisions
- `docs/releasing.md`: release process

See `GLOSSARY.md` for vocabulary. Credits: the bundled game list and chime come from Outtakes; `gpu-screen-recorder` is by dec05eba.

## Development

All development commands live in `mise.toml`:

```sh
nix-shell
mise check             # text, AppStream, ADR, blood check and blood test
mise build             # bin/killcam, bin/killcamctl, bin/killcamd and bin/share-proxy
mise smoke             # fake GSR + real ffmpeg end-to-end daemon smoke test
mise verify            # check and smoke test
mise run install-hooks # enable the repo pre-commit check hook
```

Build a standalone share proxy container from the repository root:

```sh
podman build -f packages/share-proxy/Dockerfile -t killcam-share-proxy .
```

## Flatpak

```sh
nix-shell
mise run deploy-flatpak
```

`deploy-flatpak` rebuilds and installs the Flatpak, restarts the app, and prints the daemon status. Use `mise run build-flatpak` to build and install without launching it.

The Flatpak release workflow runs on `v*` tags. See `docs/releasing.md`.
