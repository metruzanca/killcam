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
    pkgs.dbus
  ];
in
pkgs.mkShell {
  name = "killcam";

  nativeBuildInputs = [
    pkgs.clang
    pkgs.pkg-config
    pkgs.python3
    pkgs.dbus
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
    export BLOOD_CC="$(command -v clang)"
  '';
}
