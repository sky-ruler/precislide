{
  description = "Universal Linux multi-finger touchpad gesture engine and studio";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  };

  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" ];
      forAllSystems = nixpkgs.lib.genAttrs systems;
    in {
      packages = forAllSystems (system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
        in {
          precislide = pkgs.stdenv.mkDerivation {
            pname = "precislide";
            version = "0.7.0";
            src = ./.;

            nativeBuildInputs = [ pkgs.pkg-config ];
            buildInputs = [
              pkgs.dbus
              pkgs.pipewire
              pkgs.libpulseaudio
              pkgs.alsa-lib
              pkgs.systemdLibs
              pkgs.libevdev
              pkgs.ddcutil
            ];

            makeFlags = [ "PREFIX=$(out)" ];
            installTargets = [ "install" ];
            doCheck = true;

            meta = with pkgs.lib; {
              description = "Universal Linux precision touchpad gesture daemon";
              homepage = "https://github.com/sky-ruler/precislide";
              license = licenses.mit;
              platforms = platforms.linux;
              mainProgram = "precislide";
            };
          };
          default = self.packages.${system}.precislide;
        }
      );

      devShells = forAllSystems (system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
        in {
          default = pkgs.mkShell {
            packages = with pkgs; [
              gcc
              gnumake
              meson
              ninja
              pkg-config
              cargo
              rustc
              dbus
              pipewire
              libpulseaudio
              alsa-lib
              systemdLibs
              libevdev
              ddcutil
              wayland
              libxkbcommon
              fontconfig
              freetype
              libGL
            ];
          };
        }
      );
    };
}
