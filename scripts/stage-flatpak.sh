#!/bin/sh
# Stages the Blood toolchain, Clang wrapper and wgpu-native headers/library for
# the Flatpak sandbox in flatpak-stage/.
set -eu
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"

blood_version="0.0.25"
toolchain="${BLOOD_TOOLCHAIN_DIR:-${BLOOD_HOME:-$HOME/.blood}/toolchains/v$blood_version}"

rm -rf flatpak-stage
mkdir -p flatpak-stage/wgpu/include flatpak-stage/wgpu/lib flatpak-stage/toolchain

if [ -x "$toolchain/blood" ] && [ -d "$toolchain/std-store" ]; then
  cp -a "$toolchain"/. flatpak-stage/toolchain/
else
  case "$(uname -m)" in
    x86_64)
      archive="blood-$blood_version-linux-x86_64.tar.gz"
      sha256="0c5e90877eda2a174500dbe02f37b35b0c5e771a7e60919b3eb42cb517fd7e84"
      ;;
    aarch64|arm64)
      archive="blood-$blood_version-linux-arm64.tar.gz"
      sha256="68a0dd09f4386ee8a39c4120857e015fc94afa1830ca98341bb7a0fb294b2249"
      ;;
    *)
      echo "stage-flatpak: unsupported architecture $(uname -m)" >&2
      exit 1
      ;;
  esac
  tmp="${TMPDIR:-/tmp}/killcam-blood-$blood_version"
  mkdir -p "$tmp"
  url="https://github.com/anomalyco/blood/releases/download/v$blood_version/$archive"
  curl -fsSL "$url" -o "$tmp/$archive"
  printf '%s  %s\n' "$sha256" "$tmp/$archive" | sha256sum -c -
  tar -xzf "$tmp/$archive" -C flatpak-stage/toolchain
fi

nix_build() {
  env -u LD_LIBRARY_PATH NIX_CONFIG='build-users-group =' \
    nix --extra-experimental-features 'nix-command flakes' \
    build --no-link --print-out-paths "$1"
}

cp "$(nix_build nixpkgs#wgpu-native.dev)"/include/webgpu/*.h flatpak-stage/wgpu/include/
cp "$(nix_build nixpkgs#wgpu-native)"/lib/libwgpu_native.so flatpak-stage/wgpu/lib/

clang_bin="$(nix_build nixpkgs#llvmPackages.clang-unwrapped)/bin/clang"
mkdir -p flatpak-stage/toolchain/bin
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
