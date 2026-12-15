{
  description = "Dev shell for Öffi Display (ESP32 MicroPython firmware + Flask API proxy)";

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

      # Not in nixpkgs. Console script `font_to_py` converts ttf/otf fonts into
      # the MicroPython font modules vendored in src/external/.
      font-to-py = python.pkgs.buildPythonPackage rec {
        pname = "font_to_py";
        version = "0.44.2";
        pyproject = true;

        src = pkgs.fetchPypi {
          inherit pname version;
          hash = "sha256-I97FNuW3nn157KKFo0e8+j+mSodOkLF5a5iWhUJwUIg=";
        };

        build-system = [
          python.pkgs.setuptools
          python.pkgs.wheel
        ];
        dependencies = [ python.pkgs.freetype-py ];

        # upstream ships no tests
        doCheck = false;
      };

      devPython = python.withPackages (
        ps: [
          # api-proxy/requirements.txt (run the proxy without Docker)
          ps.flask
          ps.gunicorn
          ps.requests

          # root requirements.txt tooling; esptool's own deps come with pkgs.esptool
          ps.pyserial
          font-to-py
        ]
      );
    in
    {
      devShells.${system}.default = pkgs.mkShell {
        packages = [
          devPython
          pkgs.esptool # flash MicroPython firmware to the ESP32
          pkgs.mpremote # copy src/ to the device, serial REPL
          pkgs.micropython # unix port, for local logic checks
          pkgs.picocom # serial monitor (picocom -b 115200 /dev/ttyUSB0)
        ];

        shellHook = ''
          echo "Öffi Display dev shell"
          echo "  proxy:      cd api-proxy && flask --app oeffi-proxy run"
          echo "  deploy:     mpremote connect /dev/ttyUSB0 fs cp -r src/. :"
          echo "  flash:      esptool --port /dev/ttyUSB0 write-flash 0x1000 firmware.bin"
          echo "  serial:     picocom -b 115200 /dev/ttyUSB0"
          echo "note: serial access needs your user in the 'dialout' group."
        '';
      };
    };
}
