{
  description = "Settings GUI for the Niri Wayland compositor";

  inputs = {
    nixpkgs.url = "https://channels.nixos.org/nixos-unstable/nixexprs.tar.zst";
  };

  outputs = { self, nixpkgs }:
    let
      inherit (nixpkgs.lib) genAttrs;
      systems = [ "x86_64-linux" "aarch64-linux" ];
      forEachSystem = f: genAttrs systems (system: f {
        pkgs = nixpkgs.legacyPackages.${system};
      });
    in {
      packages = forEachSystem ({ pkgs }: rec {
        default = pkgs.callPackage ./nix/package.nix { };
        niri-settings = default;
      });

      devShells = forEachSystem ({ pkgs }:
        let package = self.packages.${pkgs.stdenv.hostPlatform.system}.default;
        in {
          default = pkgs.mkShell {
            inputsFrom = [ package ];
            packages = [ pkgs.meson pkgs.ninja pkgs.pkg-config pkgs.just pkgs.python3 ];
            shellHook = ''
              export NIRI_SETTINGS_ASSETS_DIR="$PWD/assets"
              export NIRI_SETTINGS_LIBRARY_ASSETS_DIR="$PWD/vendor/noctalia-ui/assets"
              export PYTHONPATH="$PWD''${PYTHONPATH:+:$PYTHONPATH}"
              echo "niri-settings dev shell | meson setup build && meson compile -C build"
            '';
          };
        });

      apps = forEachSystem ({ pkgs }: {
        default = {
          type = "app";
          program = "${self.packages.${pkgs.stdenv.hostPlatform.system}.default}/bin/niri-settings";
        };
      });
    };
}
