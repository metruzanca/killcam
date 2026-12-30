#!/bin/sh
# Stages the Flatpak build inputs, builds the Flatpak, and installs it for the
# current user.
set -eu
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"

sh scripts/stage-flatpak.sh

state_dir="${FLATPAK_STATE_DIR:-$root/.flatpak-builder}"
build_dir="${FLATPAK_BUILD_DIR:-$root/flatpak/build}"
rm -rf "$build_dir"
mkdir -p "$state_dir" "$build_dir"

flatpak-builder \
  --user --install --force-clean --disable-rofiles-fuse \
  --default-branch=stable \
  --state-dir="$state_dir" \
  "$build_dir" \
  flatpak/io.github.metruzanca.Killcam.yml

echo "Installed io.github.metruzanca.Killcam (stable)"
