# Killcam

Instant-replay game clipping for Linux, rewritten in [Blood](https://github.com/anomalyco/blood). Press **F9** while playing to save the last 30 seconds. The daemon keeps `gpu-screen-recorder` running in a 2 minute replay buffer and finalizes each clip with `ffmpeg`.

This repository replaces the Rust Outtakes implementation. On-disk formats, file names, and default paths stay compatible so existing clips and settings keep working.

## Status

Ported and tested in Blood:

- `killcamd` daemon with Unix-socket JSON IPC, auto-restarting recorder supervision, queued save handling, game tag detection, `ffprobe` metadata, exact trims with NVENC then libx264 fallback, derived Mix track, thumbnails, versions, restore, delete, reveal, settings, S3 SigV4 signing and upload, sound chime, evdev hotkey polling, autostart file, and audio device/stream listing.
- `killcamctl` CLI for every daemon method.
- Core domain modules with parity tests: config and secrets, sidecar library, clip naming and timestamps, tags, game list, audio track builder, ffmpeg arguments, share presets, S3 SigV4.
- `share-proxy`, the native UI, and the tray icon are not ported yet.

## Build and run

```sh
mise check      # blood check and blood test
mise build      # bin/killcamctl and bin/killcamd
mise smoke      # fake GSR + real ffmpeg end-to-end daemon smoke test
```

The host needs `gpu-screen-recorder` and `gsr-cli` (gpu-screen-recorder 6.1.x), plus `ffmpeg`, `ffprobe`, and `pw-play`. Your user must be in the `input` group for `/dev/input/event*` hotkeys unless you bind the hotkey outside the daemon.

```sh
bin/killcamd &
bin/killcamctl status
bin/killcamctl save
bin/killcamctl list
bin/killcamctl trim <id> 0.5 8.0
bin/killcamctl update <id> "Title" "Game" "tag1, tag2"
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

Sidecars use the existing `ClipMeta` schema, including `shares` records and `_vN.mp4` versions. Clip files keep the `Outtakes_` prefix so existing libraries and share keys stay stable.

## Layout

- `core/`: config, library, media commands, upload signing, audio tracks, games, timestamps, keys
- `platform/`: recorder process management, evdev hotkeys, chime, audio/stream queries, autostart, S3 transport
- `rpc/`: JSON line protocol and client over `std.sys.Unix`
- `daemon/`: `killcamd`
- `cli/`: `killcamctl`
- `scripts/smoke-daemon.sh`: end-to-end daemon test
- `docs/adr/`: design decisions

See `GLOSSARY.md` for vocabulary. Credits: the bundled game list and chime come from Outtakes; `gpu-screen-recorder` is by dec05eba.
