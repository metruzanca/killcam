{ lib
, stdenv
, stdenvNoCC
, bash
, coreutils
, git
, cacert
, fetchurl
, autoPatchelfHook
, makeWrapper
, clang
, pkg-config
, dbus
, glib
, wgpu-native
, gst_all_1
, libGL
, libX11
, libXcursor
, libXrandr
, libXi
, libxcb
, libxkbcommon
, wayland
, wayland-protocols
, vulkan-loader
, pipewire
, ffmpeg
, freetype
, harfbuzz
, fontconfig
}:

let
  version = "0.1.0";
  bloodVersion = "0.0.25";
  src = lib.cleanSourceWith {
    src = ../.;
    filter = path: type:
      let base = baseNameOf path;
      in !(builtins.elem base [
        ".git" ".dev" "bin" ".flatpak-builder" "flatpak-stage" "flatpak" "result" ".blood"
      ]);
  };


  bloodSrc = fetchurl ({
    url = "https://github.com/anomalyco/blood/releases/download/v${bloodVersion}/blood-${bloodVersion}-linux-x86_64.tar.gz";
    hash = "sha256-DF6Qh37aKhdFANvgLzezWwxedxp+YJGbPrQstRf9foQ=";
  } // lib.optionalAttrs (stdenv.hostPlatform.system == "aarch64-linux") {
    url = "https://github.com/anomalyco/blood/releases/download/v${bloodVersion}/blood-${bloodVersion}-linux-arm64.tar.gz";
    hash = "sha256-aKDdCfQ4buijnEEghX4BX8lK+hgwypg0G7eg+ylLIkk=";
  });

  blood = stdenv.mkDerivation {
    pname = "blood";
    inherit bloodVersion;
    version = bloodVersion;
    src = bloodSrc;
    nativeBuildInputs = [ autoPatchelfHook ];
    buildInputs = [ stdenv.cc.cc.lib ];
    dontBuild = true;
    unpackPhase = ''
      runHook preUnpack
      tar -xzf $src
      runHook postUnpack
    '';
    sourceRoot = ".";
    installPhase = ''
      mkdir -p $out
      cp -a blood std-store $out/
    '';
  };

  # Only manifests and lockfile are needed to fetch dependency sources. Keeping
  # this tree minimal makes the fixed-output hash independent of app edits.
  depsSrc = stdenvNoCC.mkDerivation {
    name = "killcam-blood-deps-src";
    builder = "${bash}/bin/bash";
    args = [ "-c" ''
      export PATH=${coreutils}/bin:${bash}/bin
      mkdir -p $out/packages/killcam $out/packages/share-proxy \
        $out/third_party/abi $out/third_party/color $out/third_party/gpu \
        $out/third_party/motion $out/third_party/ui $out/third_party/ui_app \
        $out/third_party/ui_authority $out/third_party/ui_doc \
        $out/third_party/ui_handoff $out/third_party/ui_render_plan \
        $out/third_party/ui_tokens
      cp ${../workspace.blood} $out/workspace.blood
      cp ${../package.lock} $out/package.lock
      cp ${../packages/killcam/package.blood} $out/packages/killcam/package.blood
      cp ${../packages/share-proxy/package.blood} $out/packages/share-proxy/package.blood
      cp ${../third_party/abi/package.blood} $out/third_party/abi/package.blood
      cp ${../third_party/color/package.blood} $out/third_party/color/package.blood
      cp ${../third_party/gpu/package.blood} $out/third_party/gpu/package.blood
      cp ${../third_party/motion/package.blood} $out/third_party/motion/package.blood
      cp ${../third_party/ui/package.blood} $out/third_party/ui/package.blood
      cp ${../third_party/ui_app/package.blood} $out/third_party/ui_app/package.blood
      cp ${../third_party/ui_authority/package.blood} $out/third_party/ui_authority/package.blood
      cp ${../third_party/ui_doc/package.blood} $out/third_party/ui_doc/package.blood
      cp ${../third_party/ui_handoff/package.blood} $out/third_party/ui_handoff/package.blood
      cp ${../third_party/ui_render_plan/package.blood} $out/third_party/ui_render_plan/package.blood
      cp ${../third_party/ui_tokens/package.blood} $out/third_party/ui_tokens/package.blood
    '' ];
  };

  # Fetch the Blood package dependencies into a reproducible cache so the
  # source build needs no network access inside the Nix sandbox.
  bloodDeps = stdenvNoCC.mkDerivation {
    name = "killcam-blood-deps-${bloodVersion}";
    src = depsSrc;
    nativeBuildInputs = [ bash coreutils git blood ];
    buildInputs = [ stdenv.cc.cc.lib ];
    builder = "${bash}/bin/bash";
    args = [ "-c" ''
      set -eu
      export HOME=$TMPDIR
      export PATH=${blood}:${coreutils}/bin:${bash}/bin:${git}/bin:$PATH
      mkdir -p $out $HOME
      cd $src
      BLOOD_PKG_CACHE=$out blood pkg fetch
      # The git mirror contains upstream refs from fetch time, so drop it to
      # keep this fixed-output derivation reproducible.
      rm -rf $out/git
    '' ];
    outputHashMode = "recursive";
    outputHash = "sha256-hYB51w+tpm5DqAA81GSbsDVSut6pedLwWjja1n9B5w0=";
  };

  plugins = [
    gst_all_1.gst-plugins-base
    gst_all_1.gst-plugins-good
    gst_all_1.gst-plugins-bad
    gst_all_1.gst-libav
    gst_all_1.gst-plugins-rs
  ];

  runtimeLibs = [
    dbus.lib
    glib
    gst_all_1.gstreamer
    gst_all_1.gst-plugins-base
    libGL
    libX11
    libXcursor
    libXrandr
    libXi
    libxcb
    libxkbcommon
    pipewire
    vulkan-loader
    wayland
    wgpu-native
  ];

  runtimeRpath = lib.makeLibraryPath runtimeLibs;
in

stdenv.mkDerivation {
  pname = "killcam";
  inherit version;

  inherit src;
  nativeBuildInputs = [
    autoPatchelfHook
    clang
    makeWrapper
    pkg-config
    blood
  ];

  buildInputs = runtimeLibs ++ [
    dbus.dev
    glib.dev
    gst_all_1.gstreamer.dev
    gst_all_1.gst-plugins-base.dev
    wgpu-native
    ffmpeg
    pipewire
    wayland
    wayland-protocols
    libxkbcommon
    libxcb
    freetype
    harfbuzz
    fontconfig
    stdenv.cc.cc.lib
  ];

  strictDeps = true;
  dontConfigure = true;

  buildPhase = ''
    runHook preBuild

    export HOME=$TMPDIR/home
    export XDG_CACHE_HOME=$TMPDIR/cache
    mkdir -p "$HOME" "$XDG_CACHE_HOME" "$TMPDIR/build"
    cp -r ${bloodDeps} "$TMPDIR/pkg-cache"
    chmod -R u+rwX "$TMPDIR/pkg-cache"
    export BLOOD_PKG_CACHE="$TMPDIR/pkg-cache"
    export SSL_CERT_FILE=${cacert}/etc/ssl/certs/ca-bundle.crt

    cat > "$TMPDIR/clang-wrap" <<WRAP
    #!/bin/sh
    exec ${clang}/bin/clang \
      -I${dbus.dev}/include/dbus-1.0 \
      -I${dbus.lib}/lib/dbus-1.0/include \
      -I${wgpu-native.dev}/include \
      $(pkg-config --cflags gstreamer-1.0 gstreamer-app-1.0 gobject-2.0 glib-2.0) \
      $(pkg-config --libs-only-L gstreamer-1.0 gstreamer-app-1.0 gobject-2.0 glib-2.0) \
      -Wl,-rpath,${runtimeRpath} \
      -L${wgpu-native}/lib -lwgpu_native \
      -L${dbus.lib}/lib -ldbus-1 \
      "\$@"
    WRAP
    chmod +x "$TMPDIR/clang-wrap"
    export BLOOD_CC="$TMPDIR/clang-wrap"
    export BLOOD_GIT=${git}/bin/git

    ${blood}/blood build killcam.gui.main -o "$TMPDIR/build/killcam"
    ${blood}/blood build killcam.cli.main -o "$TMPDIR/build/killcamctl"
    ${blood}/blood build killcam.daemon.main -o "$TMPDIR/build/killcamd"
    ${blood}/blood build share_proxy.main -o "$TMPDIR/build/share-proxy"

    runHook postBuild
  '';

  installPhase = ''
    runHook preInstall
    mkdir -p $out/bin $out/share/applications $out/share/metainfo \
      $out/share/icons/hicolor/scalable/apps
    install -Dm755 "$TMPDIR/build/killcam" $out/bin/killcam
    install -Dm755 "$TMPDIR/build/killcamctl" $out/bin/killcamctl
    install -Dm755 "$TMPDIR/build/killcamd" $out/bin/killcamd
    install -Dm755 "$TMPDIR/build/share-proxy" $out/bin/share-proxy
    install -Dm644 data/io.github.metruzanca.Killcam.desktop \
      $out/share/applications/io.github.metruzanca.Killcam.desktop
    install -Dm644 data/io.github.metruzanca.Killcam.metainfo.xml \
      $out/share/metainfo/io.github.metruzanca.Killcam.metainfo.xml
    for icon in data/icons/*.svg; do
      install -Dm644 "$icon" "$out/share/icons/hicolor/scalable/apps/$(basename "$icon")"
    done
    runHook postInstall
  '';

  postFixup = ''
    pluginPath="${lib.makeSearchPath "lib/gstreamer-1.0" plugins}"
    wrapProgram "$out/bin/killcam" \
      --prefix GST_PLUGIN_SYSTEM_PATH_1_0 : "$pluginPath"
  '';

  meta = with lib; {
    description = "Instant-replay game clipping with multi-track audio";
    homepage = "https://github.com/metruzanca/killcam";
    license = licenses.mit;
    platforms = [ "x86_64-linux" "aarch64-linux" ];
    mainProgram = "killcam";
  };
}
