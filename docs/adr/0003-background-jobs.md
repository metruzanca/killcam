# 0003: Background media jobs and non-blocking recorder transitions

## Context

The daemon is a single request loop for the Unix-socket RPC server, tray, recorder supervision, hotkeys, and UI lifecycle. Running ffmpeg trims, S3 uploads, or recorder shutdown inside a request handler blocks every other RPC response, including the UI status polling that drives the window and video preview.

## Decision

Save, share/upload, and trim media work runs in detached `killcamd` worker processes. `killcamd --save-clip <job_id>`, `--share-clip <job_id>`, and `--trim-clip <job_id>` re-enter the binary as workers before the daemon loop starts. The daemon writes upload and trim job payloads under `upload-jobs/` and `trim-jobs/` in the cache directory, launches workers through the platform services, tracks active children, and reaps them from its poll loop.

Save and trim workers write `SaveResult` JSON under `save-results/` and `trim-results/`. Upload workers update the clip share record on the sidecar directly and record share errors there. The daemon deletes job and result files when reaping and records the latest failure in `last_clip_error`. Upload and trim queues run FIFO with one active worker per queue; save workers can run concurrently.

Recorder stop and restart use the same non-blocking pattern. The daemon sends SIGTERM, tracks a 1.5 second deadline in its poll loop, force-kills after the deadline, and settles the state without sleeping inside the RPC handler.

`Status` exposes `saving`, `trimming_clip_id`, `stopping`, `recording_enabled`, and `last_clip_error`. The UI polls every 500 ms and shows local progress indicators while queued or active work runs.

## Consequences

- RPC handlers return immediately for save, trim, share, and stop/start recording requests.
- The UI can keep polling status, playing video, and accepting input while ffmpeg encodes, S3 uploads, or recorder shutdown run.
- Adding a background job touches the RPC status type, daemon queue/worker/reap code, daemon worker CLI branch, worker launcher in `platform/services.blood`, and UI state/message handling.
- Job and result files left in the cache directory after a crash are safe to delete.
