{
  lib,
  stdenv,
  meson,
  ninja,
  pkg-config,
  wayland-scanner,
  wayland,
  wayland-protocols,
  libGL,
  libglvnd,
  freetype,
  fontconfig,
  cairo,
  pango,
  harfbuzz,
  libxkbcommon,
  glib,
  libwebp,
  libjxl,
  librsvg,
  stb,
  fetchFromGitHub,
  nlohmann_json,
  python3,
  makeWrapper,
}:
let
  version = lib.fileContents ../VERSION;
  root = ../.;
  src = lib.cleanSourceWith {
    src = root;
    filter =
      path: type:
      let
        pathString = toString path;
        name = baseNameOf pathString;
        atRoot = dirOf pathString == toString root;
      in
      lib.cleanSourceFilter path type
      && !(atRoot && type == "directory" && (name == "build" || lib.hasPrefix "build-" name))
      && !(atRoot && (name == "result" || lib.hasPrefix "result-" name));
  };
  stb' = stb.overrideAttrs (_: {
    version = "unstable-2025-10-26";
    src = fetchFromGitHub {
      owner = "nothings";
      repo = "stb";
      rev = "f1c79c02822848a9bed4315b12c8c8f3761e1296";
      hash = "sha256-BlyXJtAI7WqXCTT3ylww8zoG0hBxaojJnQDvdQOXJPE=";
    };
  });
  pythonEnv = python3.withPackages (ps: [ ]);
  backend = stdenv.mkDerivation {
    pname = "niri-settings-backend";
    inherit version src;
    dontBuild = true;
    installPhase = ''
      runHook preInstall
      mkdir -p $out/lib/niri-settings $out/bin
      cp -r niri_settings $out/lib/niri-settings/niri_settings
      cat > $out/bin/niri-settings-backend <<'EOF'
      #!/bin/sh
      export PYTHONPATH="@out@/lib/niri-settings''${PYTHONPATH:+:$PYTHONPATH}"
      exec @python@/bin/python3 -m niri_settings "$@"
      EOF
      substituteInPlace $out/bin/niri-settings-backend \
        --replace-fail "@out@" "$out" \
        --replace-fail "@python@" "${pythonEnv}"
      chmod +x $out/bin/niri-settings-backend
      runHook postInstall
    '';
  };
in
stdenv.mkDerivation {
  pname = "niri-settings";
  inherit version src;

  nativeBuildInputs = [
    meson
    ninja
    pkg-config
    wayland-scanner
    makeWrapper
  ];

  buildInputs = [
    wayland
    wayland-protocols
    libGL
    libglvnd
    freetype
    fontconfig
    cairo
    pango
    harfbuzz
    libxkbcommon
    glib
    libwebp
    libjxl
    librsvg
    stb'
    nlohmann_json
  ];

  mesonBuildType = "release";

  postInstall = ''
    wrapProgram $out/bin/niri-settings \
      --prefix PATH : ${lib.makeBinPath [ backend pythonEnv ]} \
      --set-default NIRI_SETTINGS_BACKEND ${backend}/bin/niri-settings-backend
  '';

  passthru = {
    inherit backend;
  };

  meta = with lib; {
    description = "Settings GUI for the Niri Wayland compositor";
    license = licenses.mit;
    platforms = platforms.linux;
    mainProgram = "niri-settings";
  };
}
