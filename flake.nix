{
  description = "Offline and cloud voice input for Linux desktops (Fcitx5, IBus)";

  nixConfig = {
    extra-substituters = [ "https://fcitx5-vinput.cachix.org" ];
    extra-trusted-public-keys = [ "fcitx5-vinput.cachix.org-1:XpX3AA6+dDIX4qJhb1QM7sbTwX6/qSlGvW8Z5NK6XdU=" ];
  };

  inputs = {
    nixpkgs.url = "github:nixos/nixpkgs?ref=nixos-unstable";
    sherpa-onnx.url = "github:vinput-universe/sherpa-onnx-flake";
    sherpa-onnx.inputs.nixpkgs.follows = "nixpkgs";
  };

  outputs =
    {
      self,
      nixpkgs,
      sherpa-onnx,
    }:
    let
      systems = [
        "x86_64-linux"
        "aarch64-linux"
      ];

      forAllSystems = nixpkgs.lib.genAttrs systems;
      pkgsFor = system: import nixpkgs { inherit system; };
      version = nixpkgs.lib.removeSuffix "\n" (builtins.readFile ./VERSION);
    in
    {
      inherit version;

      packages = forAllSystems (
        system:
        let
          pkgs = pkgsFor system;
          lib = pkgs.lib;
          sherpa-deps = sherpa-onnx.packages.${system};
          commandProviderPath = lib.makeBinPath [ pkgs.python3 ];
          commandProviderLibraryPath = lib.makeLibraryPath [
            pkgs.libevdev
            pkgs.libopus
            pkgs.openssl
            pkgs.systemdLibs
          ];

          makeVinputPackage =
            {
              pname,
              frontend,
              enableLocalAsr,
              description,
            }:
            let
              isFcitx5 = frontend == "fcitx5";
              isIbus = frontend == "ibus";
            in
            pkgs.stdenv.mkDerivation {
              inherit pname version;
              src = self;

              nativeBuildInputs =
                (with pkgs; [
                  cmake
                  pkg-config
                  gettext
                  makeBinaryWrapper
                  qt6.qttools
                  qt6.wrapQtAppsHook
                  autoPatchelfHook
                ])
                ++ lib.optionals isFcitx5 [ pkgs.fcitx5 ];

              buildInputs =
                (with pkgs; [
                  systemdLibs
                  curl
                  libarchive
                  libevdev
                  libpulseaudio
                  qt6.qtbase
                  clang
                  mold
                ])
                ++ lib.optionals isFcitx5 [ pkgs.fcitx5 ]
                ++ lib.optionals isIbus [
                  pkgs.ibus
                  pkgs.glib
                ]
                ++ lib.optionals enableLocalAsr [
                  pkgs.onnxruntime
                  sherpa-deps.sherpa-onnx
                ];

              cmakeFlags = [
                "-DCMAKE_BUILD_TYPE=Release"
                "-DVINPUT_BUILD_CORE=ON"
                "-DVINPUT_ENABLE_LOCAL_ASR=${if enableLocalAsr then "ON" else "OFF"}"
                "-DVINPUT_BUILD_FCITX5_ADDON=${if isFcitx5 then "ON" else "OFF"}"
                "-DVINPUT_BUILD_FCITX4_ADDON=OFF"
                "-DVINPUT_BUILD_IBUS_FRONTEND=${if isIbus then "ON" else "OFF"}"
                "-DBUILD_TESTING=OFF"
                # pkg-config udevdir resolves to a read-only systemd store path here;
                # the UDEV_RULES_DIR override (issue #684) redirects into this output.
                "-DUDEV_RULES_DIR=${builtins.placeholder "out"}/lib/udev/rules.d"
                "-DCMAKE_C_COMPILER=clang"
                "-DCMAKE_CXX_COMPILER=clang++"
                "-DCMAKE_LINKER=mold"
                "-DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=mold"
                "-DCMAKE_SHARED_LINKER_FLAGS=-fuse-ld=mold"
                "-DCMAKE_MODULE_LINKER_FLAGS=-fuse-ld=mold"
              ];

              postInstall = ''
                ${lib.optionalString enableLocalAsr ''
                  rm -f $out/lib/vinput/libonnxruntime.so
                ''}

                for program in "$out"/bin/*; do
                  wrapProgram "$program" \
                    --prefix PATH : ${commandProviderPath} \
                    --prefix LD_LIBRARY_PATH : ${commandProviderLibraryPath} \
                    --set-default VINPUT_ASR_LIBOPUS_PATH "${lib.getLib pkgs.libopus}/lib/libopus.so.0" \
                    --set-default VINPUT_TRIGGER_LIBUDEV_PATH "${lib.getLib pkgs.systemdLibs}/lib/libudev.so.1" \
                    --set-default VINPUT_TRIGGER_LIBEVDEV_PATH "${lib.getLib pkgs.libevdev}/lib/libevdev.so.2"
                done
              '';

              meta = {
                inherit description;
                homepage = "https://github.com/vinput-universe/vinput";
                license = lib.licenses.gpl3Only;
                platforms = systems;
                mainProgram = "vinput";
              };
            };
        in
        {
          fcitx5-vinput = makeVinputPackage {
            pname = "fcitx5-vinput";
            frontend = "fcitx5";
            enableLocalAsr = true;
            description = "Voice input for Fcitx5 with local and cloud ASR";
          };

          fcitx5-vinput-lite = makeVinputPackage {
            pname = "fcitx5-vinput-lite";
            frontend = "fcitx5";
            enableLocalAsr = false;
            description = "Voice input for Fcitx5, built without local ASR";
          };

          ibus-vinput = makeVinputPackage {
            pname = "ibus-vinput";
            frontend = "ibus";
            enableLocalAsr = true;
            description = "Voice input for IBus with local and cloud ASR";
          };

          ibus-vinput-lite = makeVinputPackage {
            pname = "ibus-vinput-lite";
            frontend = "ibus";
            enableLocalAsr = false;
            description = "Voice input for IBus, built without local ASR";
          };
        }
      );

      devShells = forAllSystems (
        system:
        let
          pkgs = pkgsFor system;
          sherpa-deps = sherpa-onnx.packages.${system};
        in
        {
          default = pkgs.mkShell {
            packages = with pkgs; [
              cmake
              fcitx5
              ibus
              glib
              pkg-config
              gettext
              systemdLibs
              curl
              libarchive
              libevdev
              libpulseaudio
              onnxruntime
              qt6.qtbase
              qt6.qttools
              qt6.wrapQtAppsHook
              sherpa-deps.sherpa-onnx
            ];
          };
        }
      );
    };
}
