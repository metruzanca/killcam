#!/bin/sh
# Stages the local Blood toolchain, Clang and wgpu-native for the Flatpak
# sandbox, builds the Flatpak, and installs it for the current user.
set -eu
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"

blood_home="${BLOOD_HOME:-$HOME/.blood}"
toolchain="$blood_home/toolchains/v0.0.25"
if [ ! -x "$toolchain/blood" ]; then
  echo "build-flatpak: missing Blood toolchain at $toolchain" >&2
  exit 1
fi

rm -rf flatpak-stage
mkdir -p flatpak-stage/wgpu/include flatpak-stage/wgpu/lib
cp -al "$toolchain" flatpak-stage/toolchain
mkdir -p flatpak-stage/toolchain/bin
cp "$(nix eval --raw nixpkgs#wgpu-native.dev.outPath)"/include/webgpu/*.h flatpak-stage/wgpu/include/
cp "$(nix eval --raw nixpkgs#wgpu-native.outPath)"/lib/libwgpu_native.so flatpak-stage/wgpu/lib/

clang_bin="$(nix eval --raw nixpkgs#llvmPackages.clang-unwrapped.outPath)/bin/clang"
cat > flatpak-stage/toolchain/bin/clang <<WRAP
#!/bin/sh
is_compile=0
for arg in "\$@"; do
  [ "\$arg" = "-c" ] && is_compile=1
done
if [ "\$is_compile" = 1 ]; then
  exec "$clang_bin" "\$@"
fi
exec "$clang_bin" -Wl,--dynamic-linker=/lib64/ld-linux-x86-64.so.2 -Wl,-rpath,/app/lib "\$@"
WRAP
chmod +x flatpak-stage/toolchain/bin/clang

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
