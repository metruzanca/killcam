#!/bin/sh
# Runs text, metadata, ADR, type and test checks inside the Nix dev shell.
set -eu
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"

sh scripts/check-text.sh
appstreamcli validate --no-net data/io.github.metruzanca.Killcam.metainfo.xml

adr_numbers=$(ls docs/adr 2>/dev/null | sed -nE 's/^([0-9]{4}[a-z]?)-.*/\1/p')
dups=$(printf '%s\n' "$adr_numbers" | sort | uniq -d)
if [ -n "$dups" ]; then
  printf 'duplicate ADR numbers: %s\n' "$dups" >&2
  exit 1
fi

blood pkg fetch
blood check
blood test
