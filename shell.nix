{ pkgs ? import <nixpkgs> { } }:

let
  gstPlugins = [
    pkgs.gst_all_1.gst-plugins-base
    pkgs.gst_all_1.gst-plugins-good
    pkgs.gst_all_1.gst-plugins-bad
    pkgs.gst_all_1.gst-libav
    pkgs.gst_all_1.gst-plugins-rs
  ];
  runtimeLibs = [
    pkgs.glib
    pkgs.gst_all_1.gstreamer
    pkgs.gst_all_1.gst-plugins-base
    pkgs.pipewire
    pkgs.libGL
    pkgs.libX11
    pkgs.libXcursor
    pkgs.libXrandr
    pkgs.libXi
    pkgs.libxcb
    pkgs.libxkbcommon
    pkgs.wayland
    pkgs.vulkan-loader
    pkgs.wgpu-native
    pkgs.dbus.lib
  ];
  rpath = pkgs.lib.makeLibraryPath runtimeLibs;
in
pkgs.mkShell {
  name = "killcam";

  nativeBuildInputs = [
    pkgs.clang
    pkgs.pkg-config
    pkgs.python3
    pkgs.dbus.lib
    pkgs.flatpak-builder
    pkgs.appstream
  ];

  buildInputs = runtimeLibs ++ [
    pkgs.glib.dev
    pkgs.gst_all_1.gstreamer.dev
    pkgs.gst_all_1.gst-plugins-base.dev
    pkgs.ffmpeg
    pkgs.pipewire
    pkgs.wayland
    pkgs.wayland-protocols
    pkgs.libxkbcommon
    pkgs.libxcb
    pkgs.freetype
    pkgs.harfbuzz
    pkgs.fontconfig
    pkgs.dbus.dev
    pkgs.wgpu-native
  ];

  shellHook = ''
    export LD_LIBRARY_PATH="${pkgs.lib.makeLibraryPath runtimeLibs}:''${LD_LIBRARY_PATH:-}"
    export GST_PLUGIN_SYSTEM_PATH_1_0="${pkgs.lib.makeSearchPath "lib/gstreamer-1.0" gstPlugins}:''${GST_PLUGIN_SYSTEM_PATH_1_0:-}"
    export WGPU_NATIVE_LIB="${pkgs.wgpu-native}/lib"
    export NIX_LDFLAGS="''${NIX_LDFLAGS:-} -L${pkgs.wgpu-native}/lib -lwgpu_native"
    export SSL_CERT_FILE="${pkgs.cacert}/etc/ssl/certs/ca-bundle.crt"
    mkdir -p .dev
    gst_cflags="$(pkg-config --cflags gstreamer-1.0 gstreamer-app-1.0 gobject-2.0 glib-2.0)"
    gst_ldflags="$(pkg-config --libs-only-L gstreamer-1.0 gstreamer-app-1.0 gobject-2.0 glib-2.0)"
    cat > .dev/clang <<WRAP
#!/bin/sh
exec ${pkgs.clang}/bin/clang \\
  -I${pkgs.dbus.dev}/include/dbus-1.0 \\
  -I${pkgs.dbus.lib}/lib/dbus-1.0/include \\
  -I${pkgs.wgpu-native.dev}/include \\
  $gst_cflags \\
  $gst_ldflags \\
  -Wl,-rpath,${rpath} \\
  -L${pkgs.wgpu-native}/lib -lwgpu_native \\
  -L${pkgs.dbus.lib}/lib -ldbus-1 \\
  "\$@"
WRAP
    chmod +x .dev/clang
    export BLOOD_CC="$PWD/.dev/clang"
  '';
}
