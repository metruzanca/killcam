#!/bin/sh
# Fails when a source or config file contains a NUL byte, which makes
# grep and git treat the file as binary.
set -eu
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"
python3 - <<'PY'
import subprocess
import sys

TEXT_EXTENSIONS = (".blood", ".c", ".h", ".sh", ".md", ".toml", ".yml", ".nix", ".json", ".html", ".xml")
TEXT_NAMES = {".gitattributes", ".gitignore", "package.lock", "workspace.blood"}
bad = []
for raw in subprocess.check_output(["git", "ls-files", "-z"]).split(b"\0"):
    if not raw:
        continue
    path = raw.decode()
    if not (path.endswith(TEXT_EXTENSIONS) or path.rsplit("/", 1)[-1] in TEXT_NAMES):
        continue
    with open(path, "rb") as handle:
        if b"\0" in handle.read():
            bad.append(path)
if bad:
    for path in bad:
        print(f"NUL byte in text file: {path}", file=sys.stderr)
    sys.exit(1)
PY
