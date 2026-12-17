{
  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixpkgs-unstable";
  };

  outputs =
    { self, nixpkgs, ... }:
    let
      # List of supported systems:
      supportedSystems = nixpkgs.lib.platforms.unix;

      # Iterate over each system:
      each =
        f:
        nixpkgs.lib.genAttrs supportedSystems (
          system:
          let
            pkgs = import nixpkgs { inherit system; };
          in
          f pkgs system
        );

    in
    {
      packages = each (
        pkgs: system:
        let
          stdenvClang = pkgs.overrideCC pkgs.stdenv pkgs.llvmPackages_23.clang;
        in
        {
          default = self.packages.${system}.mzpeak;

          mzpeak = pkgs.callPackage nix/package.nix {
            # Override clang on macOS:
            stdenv = if pkgs.stdenv.hostPlatform.isDarwin then stdenvClang else pkgs.stdenv;
          };

          # Always use clang.
          mzpeak_clang = pkgs.callPackage nix/package.nix {
            stdenv = stdenvClang;
          };

          # Build dependencies with debugging symbols.
          mzpeak_debug = self.packages.${system}.mzpeak.override (_: {
            arrow-cpp = pkgs.arrow-cpp.overrideAttrs (orig: {
              cmakeBuildType = "RelWithDebInfo";
              dontStrip = true;
              hardeningDisable = (orig.hardeningDisable or [ ]) ++ [ "fortify" ];
            });
          });
        }
      );

      checks = each (pkgs: system: self.packages.${system});

      devShells = each (
        pkgs: system:
        let
          shell =
            mzpeak:
            (pkgs.mkShell.override { stdenv = mzpeak.stdenv; }) {
              name = "mzpeak shell";
              hardeningDisable = [ "fortify" ];
              inputsFrom = [ mzpeak ];
              buildInputs = [
                pkgs.clang-tools
                pkgs.python3
                pkgs.ruff
              ];
            };
        in
        {
          clang = shell self.packages.${system}.mzpeak_clang;
          default = shell self.packages.${system}.default;
          debug = shell self.packages.${system}.mzpeak_debug;
        }
      );
    };
}
