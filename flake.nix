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

      devShells = forEachSystem ({ pkgs }: {
        default = pkgs.mkShell {
          packages = [ pkgs.python3 pkgs.python3Packages.pygobject3 pkgs.gtk4 pkgs.gobject-introspection ];
          shellHook = ''
            export GI_TYPELIB_PATH="${pkgs.gtk4}/lib/girepository-1.0:${pkgs.gobject-introspection}/lib/girepository-1.0''${GI_TYPELIB_PATH:+:$GI_TYPELIB_PATH}"
            echo "niri-settings dev shell | PYTHONPATH=$PWD python3 -m niri_settings"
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
