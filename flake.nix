{
  description = "Offline and cloud voice input for Linux desktops (Fcitx5, Fcitx4, IBus)";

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

          commonMeta = {
            homepage = "https://github.com/vinput-universe/vinput";
            license = lib.licenses.gpl3Only;
            platforms = systems;
          };

          commonCompilerFlags = [
            "-DCMAKE_BUILD_TYPE=Release"
            "-DCMAKE_C_COMPILER=clang"
            "-DCMAKE_CXX_COMPILER=clang++"
            "-DCMAKE_LINKER=mold"
            "-DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=mold"
            "-DCMAKE_SHARED_LINKER_FLAGS=-fuse-ld=mold"
            "-DCMAKE_MODULE_LINKER_FLAGS=-fuse-ld=mold"
          ];

          makeCorePackage =
            {
              pname,
              enableLocalAsr,
            }:
            pkgs.stdenv.mkDerivation {
              inherit pname version;
              src = self;

              nativeBuildInputs = with pkgs; [
                cmake
                pkg-config
                gettext
                makeBinaryWrapper
                qt6.qttools
                qt6.wrapQtAppsHook
                autoPatchelfHook
              ];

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
                ++ lib.optionals enableLocalAsr [
                  pkgs.onnxruntime
                  sherpa-deps.sherpa-onnx
                ];

              cmakeFlags = commonCompilerFlags ++ [
                "-DVINPUT_BUILD_CORE=ON"
                "-DVINPUT_ENABLE_LOCAL_ASR=${if enableLocalAsr then "ON" else "OFF"}"
                "-DVINPUT_BUILD_FCITX5_ADDON=OFF"
                "-DVINPUT_BUILD_FCITX4_ADDON=OFF"
                "-DVINPUT_BUILD_IBUS_FRONTEND=OFF"
                "-DBUILD_TESTING=OFF"
                # pkg-config udevdir resolves to a read-only systemd store path here;
                # the UDEV_RULES_DIR override (issue #684) redirects into this output.
                "-DUDEV_RULES_DIR=${builtins.placeholder "out"}/lib/udev/rules.d"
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

              meta = commonMeta // {
                description =
                  if enableLocalAsr then
                    "Vinput core daemon, CLI, and GUI with local and cloud ASR"
                  else
                    "Vinput core daemon, CLI, and GUI, built without local ASR";
                mainProgram = "vinput";
              };
            };

          makeFrontendPackage =
            {
              pname,
              description,
              extraNativeBuildInputs ? [ ],
              extraBuildInputs,
              frontendFlags,
            }:
            pkgs.stdenv.mkDerivation {
              inherit pname version;
              src = self;

              nativeBuildInputs =
                (with pkgs; [
                  cmake
                  pkg-config
                  gettext
                  autoPatchelfHook
                ])
                ++ extraNativeBuildInputs;

              buildInputs =
                (with pkgs; [
                  clang
                  mold
                ])
                ++ extraBuildInputs;

              cmakeFlags =
                commonCompilerFlags
                ++ [
                  "-DVINPUT_BUILD_CORE=OFF"
                  "-DVINPUT_BUILD_GUI=OFF"
                  "-DVINPUT_ENABLE_LOCAL_ASR=OFF"
                  "-DBUILD_TESTING=OFF"
                ]
                ++ frontendFlags;

              meta = commonMeta // {
                inherit description;
              };
            };
        in
        {
          vinput = makeCorePackage {
            pname = "vinput";
            enableLocalAsr = true;
          };

          vinput-lite = makeCorePackage {
            pname = "vinput-lite";
            enableLocalAsr = false;
          };

          fcitx5-vinput = makeFrontendPackage {
            pname = "fcitx5-vinput";
            description = "Fcitx5 input method frontend for Vinput";
            extraNativeBuildInputs = [ pkgs.fcitx5 ];
            extraBuildInputs = with pkgs; [
              fcitx5
              systemdLibs
            ];
            frontendFlags = [
              "-DVINPUT_BUILD_FCITX5_ADDON=ON"
              "-DVINPUT_BUILD_FCITX4_ADDON=OFF"
              "-DVINPUT_BUILD_IBUS_FRONTEND=OFF"
            ];
          };

          ibus-vinput = makeFrontendPackage {
            pname = "ibus-vinput";
            description = "IBus input method frontend for Vinput";
            extraBuildInputs = with pkgs; [
              ibus
              glib
            ];
            frontendFlags = [
              "-DVINPUT_BUILD_FCITX5_ADDON=OFF"
              "-DVINPUT_BUILD_FCITX4_ADDON=OFF"
              "-DVINPUT_BUILD_IBUS_FRONTEND=ON"
            ];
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
