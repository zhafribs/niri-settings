{
  lib,
  stdenv,
  python3,
  gtk4,
  glib,
  gobject-introspection,
  pango,
  cairo,
  gdk-pixbuf,
  graphene,
  harfbuzz,
}:
let
  version = lib.fileContents ../VERSION;
  pythonEnv = python3.withPackages (ps: [ ps.pygobject3 ]);
  typelibs = lib.makeSearchPathOutput "lib" "lib/girepository-1.0" [
    gtk4
    pango
    cairo
    gdk-pixbuf
    graphene
    glib
    gobject-introspection
    harfbuzz
  ];
  libs = lib.makeLibraryPath [
    gtk4
    pango
    cairo
    gdk-pixbuf
    graphene
    glib
    harfbuzz
  ];
in
stdenv.mkDerivation {
  pname = "niri-settings";
  inherit version;

  src = lib.cleanSource ../.;
  dontBuild = true;

  installPhase = ''
    runHook preInstall
    mkdir -p $out/lib/niri-settings $out/bin $out/share/applications
    mkdir -p $out/share/icons/hicolor/scalable/apps
    cp -r niri_settings $out/lib/niri-settings/niri_settings
    cat > $out/bin/niri-settings <<'EOF'
  #!/bin/sh
  export PYTHONPATH="@out@/lib/niri-settings''${PYTHONPATH:+:$PYTHONPATH}"
  export GI_TYPELIB_PATH="@typelibs@''${GI_TYPELIB_PATH:+:$GI_TYPELIB_PATH}"
  export LD_LIBRARY_PATH="@libs@''${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
  export NIRI_SETTINGS_VERSION="@version@"
  exec @python@/bin/python3 -m niri_settings "$@"
  EOF
    substituteInPlace $out/bin/niri-settings \
      --replace-fail "@out@" "$out" \
      --replace-fail "@typelibs@" "${typelibs}" \
      --replace-fail "@libs@" "${libs}" \
      --replace-fail "@version@" "${version}" \
      --replace-fail "@python@" "${pythonEnv}"
    chmod +x $out/bin/niri-settings
    install -Dm644 assets/dev.noctalia.NiriSettings.desktop \
      $out/share/applications/dev.noctalia.NiriSettings.desktop
    install -Dm644 assets/niri-settings.svg \
      $out/share/icons/hicolor/scalable/apps/niri-settings.svg
    runHook postInstall
  '';

  meta = with lib; {
    description = "Settings GUI for the Niri Wayland compositor";
    license = licenses.mit;
    platforms = platforms.linux;
    mainProgram = "niri-settings";
  };
}
