{
  description = "Dev shell for Öffi Display (ESP32 C++/PlatformIO firmware + Flask API proxy)";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs =
    { nixpkgs, ... }:
    let
      system = "x86_64-linux";
      pkgs = import nixpkgs {
        inherit system;
        # esptool pulls in ecdsa, which nixpkgs marks insecure (CVE-2024-23342,
        # a signing side channel). Only used for flashing, so permit just it.
        config.allowInsecurePredicate = pkg: (pkg.pname or "") == "ecdsa";
      };
      python = pkgs.python3;

      devPython = python.withPackages (
        ps: [
          # api-proxy/requirements.txt (run the proxy without Docker)
          ps.flask
          ps.gunicorn
          ps.requests

          # data-cleanup + scripts/embed_assets.py (stdlib only) and serial tools
          ps.pyserial
        ]
      );
    in
    {
      devShells.${system}.default = pkgs.mkShell {
        packages = [
          devPython
          pkgs.platformio-core # pio: build/flash/test the C++ firmware
          pkgs.esptool # manual flashing of firmware.bin
          pkgs.picocom # serial monitor (picocom -b 115200 /dev/ttyUSB0)
        ];

        shellHook = ''
          echo "Öffi Display dev shell"
          echo "  build:      pio run -e esp32dev"
          echo "  flash:      pio run -e esp32dev -t upload"
          echo "  tests:      pio test -e native"
          echo "  serial:     pio device monitor   (or picocom -b 115200 /dev/ttyUSB0)"
          echo "  proxy:      cd api-proxy && flask --app oeffi-proxy run"
          echo "note: serial access needs your user in the 'dialout' group."
        '';
      };
    };
}
