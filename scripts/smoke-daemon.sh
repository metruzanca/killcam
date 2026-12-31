#!/bin/sh
# Exercises the daemon and ctl end to end with a fake GSR and a real ffmpeg clip.
set -eu

CTL="${1:?usage: smoke-daemon.sh <killcamctl> <killcamd>}"
DAEMON="${2:?usage: smoke-daemon.sh <killcamctl> <killcamd>}"
command -v ffmpeg >/dev/null || { echo "smoke: ffmpeg is required"; exit 0; }
command -v ffprobe >/dev/null || { echo "smoke: ffprobe is required"; exit 0; }
REAL_FFMPEG="$(command -v ffmpeg)"
case "$REAL_FFMPEG" in
  */shims/ffmpeg)
    old_ifs=$IFS
    IFS=:
    for dir in $PATH; do
      case "$dir" in
        */shims) continue ;;
      esac
      if [ -x "$dir/ffmpeg" ]; then
        REAL_FFMPEG="$dir/ffmpeg"
        break
      fi
    done
    IFS=$old_ifs
    ;;
esac

root="$(mktemp -d "${TMPDIR:-/tmp}/killcam-smoke.XXXXXX")"
daemon_pid=""
cleanup() {
  if [ -n "$daemon_pid" ]; then
    kill "$daemon_pid" 2>/dev/null || true
    wait "$daemon_pid" 2>/dev/null || true
  fi
  rm -rf "$root"
}
trap cleanup EXIT

mkdir -p "$root/bin" "$root/run" "$root/home/Videos"
chmod 700 "$root/run"
ffmpeg -hide_banner -loglevel error \
  -f lavfi -i testsrc=size=320x180:rate=30 \
  -f lavfi -i sine=frequency=440:sample_rate=48000 \
  -f lavfi -i sine=frequency=880:sample_rate=48000 -t 2 \
  -map 0:v -map 1:a -map 2:a \
  -c:v libx264 -pix_fmt yuv420p -c:a aac -shortest -y "$root/sample.mp4"

cat > "$root/bin/gpu-screen-recorder" <<'SH'
#!/bin/sh
case "$1" in
  --list-audio-devices) echo "mic|Built-in Microphone"; exit 0;;
  --list-application-audio) echo "discord"; exit 0;;
esac
trap '' TERM INT
while true; do sleep 1; done
SH
cat > "$root/bin/gsr-cli" <<'SH'
#!/bin/sh
cp "$FAKE_SAMPLE" "$FAKE_STAGING/fake-replay.mp4"
echo "$FAKE_STAGING/fake-replay.mp4"
SH
cat > "$root/bin/pw-play" <<'SH'
#!/bin/sh
exit 0
SH
cat > "$root/bin/ffmpeg" <<SH
#!/bin/sh
if [ -f "$root/trim-gate" ]; then
  sleep 2
fi
exec "$REAL_FFMPEG" "\$@"
SH
chmod +x "$root/bin"/*

export HOME="$root/home"
export XDG_RUNTIME_DIR="$root/run"
export XDG_CONFIG_HOME="$root/home/.config"
export XDG_CACHE_HOME="$root/home/.cache"
export XDG_DATA_HOME="$root/home/.local/share"
export FAKE_STAGING="$root/home/Videos/Outtakes/.outtakes/gsr"
export FAKE_SAMPLE="$root/sample.mp4"
export PATH="$root/bin:$PATH"

"$DAEMON" --background >"$root/daemon.log" 2>&1 &
daemon_pid=$!
i=0
while [ "$i" -lt 50 ]; do
  if "$CTL" status >/dev/null 2>&1; then break; fi
  sleep 0.1
  i=$((i + 1))
done

"$CTL" status | python3 -c 'import json,sys; d=json.load(sys.stdin); assert d["healthy"] and d["recording"] and d["recording_enabled"], d'
python3 - "$CTL" <<'PY'
import json, subprocess, sys, time
ctl = sys.argv[1]
start = time.monotonic()
subprocess.run([ctl, "stop-recording"], check=True, stdout=subprocess.DEVNULL)
elapsed = time.monotonic() - start
assert elapsed < 0.5, f"stop-recording blocked for {elapsed:.2f}s"
status = json.loads(subprocess.check_output([ctl, "status"]))
assert status["stopping"], status
PY
i=0
while [ "$i" -lt 100 ]; do
  stopping="$("$CTL" status | python3 -c 'import json,sys; d=json.load(sys.stdin); print(1 if d["stopping"] else 0)')"
  [ "$stopping" = 0 ] && break
  sleep 0.1
  i=$((i + 1))
done
"$CTL" status | python3 -c 'import json,sys; d=json.load(sys.stdin); assert not d["recording"] and not d["recording_enabled"] and not d["stopping"], d'
"$CTL" start-recording
i=0
while [ "$i" -lt 100 ]; do
  recording="$("$CTL" status | python3 -c 'import json,sys; d=json.load(sys.stdin); print(1 if d["recording"] and not d["stopping"] else 0)')"
  [ "$recording" = 1 ] && break
  sleep 0.1
  i=$((i + 1))
done
"$CTL" status | python3 -c 'import json,sys; d=json.load(sys.stdin); assert d["healthy"] and d["recording"] and d["recording_enabled"] and not d["stopping"], d'
"$CTL" save
"$CTL" save
i=0
while [ "$i" -lt 150 ]; do
  count="$("$CTL" list | python3 -c 'import json,sys; print(len(json.load(sys.stdin)))')"
  [ "$count" = 2 ] && break
  sleep 0.1
  i=$((i + 1))
done
"$CTL" list | python3 -c 'import json,sys; ds=json.load(sys.stdin); assert len(ds)==2 and all(not c["active_file"].startswith("Outtakes_") for c in ds), ds'
"$CTL" status | python3 -c 'import json,sys; d=json.load(sys.stdin); assert not d["saving"] and not d["last_clip_error"], d'
id="$("$CTL" list | python3 -c 'import json,sys; print(json.load(sys.stdin)[0]["id"])')"
"$CTL" update "$id" "My Clip" "Helldivers 2" "fun, coop, fun" |
  python3 -c 'import json,sys; d=json.load(sys.stdin); assert d["title"]=="My Clip" and d["game"]=="Helldivers 2" and d["tags"]==["fun","coop"] and d["active_file"]=="My-Clip.mp4", d'
test -f "$HOME/Videos/Outtakes/My-Clip.mp4"
test ! -e "$HOME/Videos/Outtakes/${id}.mp4"
: > "$root/trim-gate"
python3 - "$CTL" "$id" <<'PY'
import json, subprocess, sys, time
ctl, clip_id = sys.argv[1], sys.argv[2]
start = time.monotonic()
subprocess.run([ctl, "trim", clip_id, "0.5", "1.5"], check=True, stdout=subprocess.DEVNULL)
elapsed = time.monotonic() - start
assert elapsed < 0.5, f"trim_clip blocked for {elapsed:.2f}s"
status = json.loads(subprocess.check_output([ctl, "status"]))
assert status["trimming_clip_id"] == clip_id, status
PY
i=0
while [ "$i" -lt 150 ]; do
  trimmed="$("$CTL" list | python3 -c 'import json,sys; d=json.load(sys.stdin)[0]; print(1 if d["active_file"]=="My-Clip_v2.mp4" and len(d["versions"])==2 else 0)')"
  [ "$trimmed" = 1 ] && break
  sleep 0.1
  i=$((i + 1))
done
"$CTL" list | python3 -c 'import json,sys; d=json.load(sys.stdin)[0]; assert d["active_file"]=="My-Clip_v2.mp4" and len(d["versions"])==2 and 0.8<d["duration"]<1.2, d'
rm -f "$root/trim-gate"
"$CTL" mute "$id" "Mic, Discord" |
  python3 -c 'import json,sys; d=json.load(sys.stdin); assert d["muted_tracks"]==["Mic"], d'
"$CTL" list |
  python3 -c 'import json,sys; d=json.load(sys.stdin)[0]; assert d["muted_tracks"]==["Mic"], d'
"$CTL" mute "$id" "" |
  python3 -c 'import json,sys; d=json.load(sys.stdin); assert d["muted_tracks"]==[], d'
"$CTL" settings | python3 -c 'import json,sys; d=json.load(sys.stdin); assert d["audio_devices"][0]["name"]=="mic" and d["app_streams"]==["discord"] and d["config"]["share"]["auto_copy"] is True, d'
"$CTL" settings > "$root/settings.json"
python3 - "$root/settings.json" "$root/settings-update.json" <<'PY'
import json, sys
view = json.load(open(sys.argv[1]))
config = view["config"]
config["share"]["auto_copy"] = False
with open(sys.argv[2], "w") as out:
    json.dump({"config": config}, out)
PY
"$CTL" set-settings "$root/settings-update.json"
"$CTL" settings | python3 -c 'import json,sys; assert json.load(sys.stdin)["config"]["share"]["auto_copy"] is False'
"$CTL" delete "$id"
"$CTL" list | python3 -c 'import json,sys; assert len(json.load(sys.stdin))==1'
"$CTL" quit
wait "$daemon_pid" || true
daemon_pid=""
test ! -e "$root/run/killcam/daemon.sock"
echo "smoke ok"
