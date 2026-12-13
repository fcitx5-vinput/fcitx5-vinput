<div align="center">

# Vinput

**Voice input for Linux desktops (Fcitx5, Fcitx4, IBus) — local and cloud ASR, LLM rewriting, cross-distro packages**

[![License](https://img.shields.io/github/license/vinput-universe/vinput)](LICENSE)
[![CI](https://github.com/vinput-universe/vinput/actions/workflows/release.yml/badge.svg)](https://github.com/vinput-universe/vinput/actions/workflows/release.yml)
[![Release](https://img.shields.io/github/v/release/vinput-universe/vinput)](https://github.com/vinput-universe/vinput/releases)
[![AUR](https://img.shields.io/aur/version/fcitx5-vinput-bin)](https://aur.archlinux.org/packages/fcitx5-vinput-bin)
[![Downloads](https://img.shields.io/github/downloads/vinput-universe/vinput/total)](https://github.com/vinput-universe/vinput/releases)

[English](README.md) | [中文](README_zh.md) | [Documentation](https://vinput-universe.github.io/)

https://github.com/user-attachments/assets/5a548a68-153c-4842-bab6-926f30bb720e

</div>

## Features

- **Multi-frontend architecture** — decoupled `vinput-daemon` (`org.vinput.Daemon` D-Bus) with modular frontends for **Fcitx5** (`fcitx5-vinput`), **Fcitx4** (`fcitx4-vinput`), and **IBus** (`ibus-vinput`)
- **Two trigger modes** — tap to toggle recording, or hold to push-to-talk
- **Local & cloud ASR** — offline [sherpa-onnx](https://github.com/k2-fsa/sherpa-onnx) models or cloud providers (Doubao, Aliyun Bailian, ElevenLabs, OpenAI-compatible)
- **LLM post-processing** — error correction, formatting, translation via scenes
- **Command mode** — select text, speak an instruction, release to apply
- **GUI & CLI** — `vinput-gui` (with automatic IM environment adaptation) and `vinput` CLI
- **Cross-distro** — Arch, Fedora, openSUSE, Ubuntu/Debian, Nix, Flatpak

## Package Structure

Vinput 3.0 splits the core runtime and input-method frontends into independent packages. Pick **one core package** plus **whichever frontend package(s)** match your desktop:

| Package | Contents |
|---------|----------|
| `vinput` | Core (`vinput-daemon`, `vinput` CLI, `vinput-gui`) with local `sherpa-onnx` ASR |
| `vinput-lite` | Core (`vinput-daemon`, `vinput` CLI, `vinput-gui`) without local ONNX runtime (cloud ASR + LLM) |
| `fcitx5-vinput` | Fcitx5 addon (`fcitx5-vinput.so`) |
| `fcitx4-vinput` | Fcitx4 global module addon (`fcitx-vinput.so`) |
| `ibus-vinput` | Lightweight IBus engine (`ibus-engine-vinput`) |

## Installation

### Fedora (COPR)

```bash
sudo dnf copr enable xifan/fcitx5-vinput-bin

# Install core (vinput or vinput-lite) + your chosen frontend (fcitx5-vinput or ibus-vinput):
sudo dnf install vinput fcitx5-vinput
# Or for IBus / Lite:
sudo dnf install vinput-lite ibus-vinput
```

### openSUSE Leap

Download `vinput` (or `vinput-lite`) plus your frontend RPM (`fcitx5-vinput` or `ibus-vinput`) from [GitHub Releases](https://github.com/vinput-universe/vinput/releases/latest):

```bash
sudo zypper install ./vinput-*.rpm ./fcitx5-vinput-*.rpm
```

### Ubuntu 24.04 (PPA)

```bash
sudo add-apt-repository ppa:xifan233/ppa
sudo apt update

# Install core (vinput or vinput-lite) + your chosen frontend(s):
sudo apt install vinput fcitx5-vinput
# Or for IBus / Fcitx4 / Lite:
sudo apt install vinput-lite ibus-vinput
sudo apt install vinput fcitx4-vinput
```

### Ubuntu / Debian (manual)

Download the core `.deb` (`vinput` or `vinput-lite`) and your frontend `.deb` (`fcitx5-vinput`, `fcitx4-vinput`, or `ibus-vinput`) from [GitHub Releases](https://github.com/vinput-universe/vinput/releases/latest):

```bash
sudo apt install ./vinput_*.deb ./fcitx5-vinput_*.deb
# Or with IBus / Fcitx4 / Lite:
sudo apt install ./vinput-lite_*.deb ./ibus-vinput_*.deb
sudo apt install ./vinput_*.deb ./fcitx4-vinput_*.deb
```

### Arch Linux

Download split `.pkg.tar.zst` packages from [GitHub Releases](https://github.com/vinput-universe/vinput/releases/latest) (or build from `packaging/arch/`):

```bash
sudo pacman -U vinput-*.pkg.tar.zst fcitx5-vinput-*.pkg.tar.zst
# Or with IBus / Lite:
sudo pacman -U vinput-lite-*.pkg.tar.zst ibus-vinput-*.pkg.tar.zst
```

For Fcitx4 on Arch Linux (requires `fcitx` from AUR), build the standalone frontend using `packaging/arch/PKGBUILD.fcitx4.in`.

### Nix (flake)

Supports `x86_64-linux` and `aarch64-linux`. There is no opinionated `default` package — explicitly pick core (`vinput` or `vinput-lite`) plus your frontend (`fcitx5-vinput` or `ibus-vinput`):

```nix
inputs.vinput.url = "github:vinput-universe/vinput";

# Core packages:
#   inputs.vinput.packages.${system}.vinput
#   inputs.vinput.packages.${system}.vinput-lite
# Frontend packages:
#   inputs.vinput.packages.${system}.fcitx5-vinput
#   inputs.vinput.packages.${system}.ibus-vinput
```

Binary cache via [Cachix](https://fcitx5-vinput.cachix.org):

```nix
nixConfig = {
  extra-substituters = [ "https://fcitx5-vinput.cachix.org" ];
  extra-trusted-public-keys = [ "fcitx5-vinput.cachix.org-1:XpX3AA6+dDIX4qJhb1QM7sbTwX6/qSlGvW8Z5NK6XdU=" ];
};
```

Full Home Manager / NixOS examples in the [install docs](https://vinput-universe.github.io/install/).

### Flatpak (Fcitx5 sandboxed addon)

```bash
flatpak remote-add --if-not-exists xifan https://xifan2333.github.io/flatpak-auto/xifan.flatpakrepo

# Full version (with local sherpa-onnx runtime)
flatpak install https://xifan2333.github.io/flatpak-auto/refs/org.fcitx.Fcitx5.Addon.Vinput.flatpakref

# Lite version (cloud-only, zero local ONNX runtime)
flatpak install https://xifan2333.github.io/flatpak-auto/refs/org.fcitx.Fcitx5.Addon.Vinput.Lite.flatpakref
```

After installation, grant the extra permissions and restart Fcitx5:

```bash
flatpak override --user --socket=pulseaudio org.fcitx.Fcitx5
flatpak override --user --filesystem=xdg-config/systemd:create org.fcitx.Fcitx5
flatpak override --user --filesystem=xdg-cache org.fcitx.Fcitx5
flatpak kill org.fcitx.Fcitx5
```

### GitHub Releases

Download packages from [GitHub Releases](https://github.com/vinput-universe/vinput/releases/latest):

| Package | Applicable Systems | Notes |
|---------|--------------------|-------|
| `*ubuntu24.04_{amd64,arm64}.deb` | Ubuntu 24.04+, Linux Mint 22+ | glibc 2.39+, Qt 6; split `vinput`/`vinput-lite` + `fcitx5-vinput` + `fcitx4-vinput` + `ibus-vinput` |
| `*debian12_{amd64,arm64}.deb` | Debian 12+ and Debian 12-based distros | glibc 2.36+, Qt 6; split core + 3 frontends |
| `*debian11_{amd64,arm64}.deb` | Debian 11, Kylin V10 SP1, UOS V20, legacy Debian-based distros | glibc 2.31+, Qt 5 (`>= 5.12`); split core + 3 frontends |
| `*.rpm` | Fedora 43+, openSUSE Leap 15.6+ | Qt 6; split `vinput`/`vinput-lite` + `fcitx5-vinput` + `ibus-vinput` |
| `*.pkg.tar.zst` | Arch Linux and Arch-based distros | Qt 6; split `vinput`/`vinput-lite` + `fcitx5-vinput` + `ibus-vinput` |
| `*.flatpak` | Systems running Flatpak `org.fcitx.Fcitx5` | Sandboxed Fcitx5 addon |
| `vinput_*_linux_{x86_64,aarch64}_*.tar.gz` | Generic Linux (`x86_64` / `aarch64`) | Built on Ubuntu 24.04 baseline |

### Minimum Support Baseline & Build from Source

- **Minimum runtime baseline:** `glibc 2.31+` (`GLIBCXX_3.4.28+`), `PulseAudio` or `pipewire-pulse` (via `libpulse`), `Qt 5.12+` or `Qt 6.x`, plus any supported input method framework (`Fcitx5 >= 5.0.5`, `Fcitx4`, or `IBus`).
- **Build options:**
  - `-DVINPUT_BUILD_CORE=ON|OFF` — daemon, CLI, GUI, data, translations (default `ON`)
  - `-DVINPUT_ENABLE_LOCAL_ASR=ON|OFF` — local `sherpa-onnx` runtime (default `ON`)
  - `-DVINPUT_BUILD_FCITX5_ADDON=ON|OFF` — Fcitx5 addon (default `ON`)
  - `-DVINPUT_BUILD_FCITX4_ADDON=ON|OFF` — Fcitx4 addon (default `OFF`)
  - `-DVINPUT_BUILD_IBUS_FRONTEND=ON|OFF` — IBus engine (default `OFF`)
  - `-DVINPUT_QT_MAJOR=auto|6|5` — Qt version selection (default `auto`)

```bash
# Full core + all three frontends
sudo bash scripts/build-sherpa-onnx.sh
cmake --preset release-clang-mold \
  -DVINPUT_BUILD_FCITX5_ADDON=ON \
  -DVINPUT_BUILD_FCITX4_ADDON=ON \
  -DVINPUT_BUILD_IBUS_FRONTEND=ON
cmake --build --preset release-clang-mold
sudo cmake --install build

# Lite core + IBus frontend only
cmake --preset release-clang-mold \
  -DVINPUT_ENABLE_LOCAL_ASR=OFF \
  -DVINPUT_BUILD_FCITX5_ADDON=OFF \
  -DVINPUT_BUILD_IBUS_FRONTEND=ON
cmake --build --preset release-clang-mold
sudo cmake --install build
```

## Quick start

1. Enable and start the daemon:

```bash
systemctl --user enable --now vinput-daemon.service
```

2. Open **Vinput GUI** (`vinput-gui`) → **Resources → Models** → download and activate an ASR model (or configure a cloud ASR provider).

3. Enable your chosen frontend:

### Fcitx5 (`fcitx5-vinput`)

```bash
fcitx5 -r
```

Fcitx5 automatically loads the `Vinput` module addon. All keys can be customized in **Fcitx5 Configuration → Addons → Vinput**.

### IBus (`ibus-vinput`)

```bash
ibus restart
```

Add **Vinput Voice Input** (`vinput`) in your desktop input sources (e.g. GNOME Settings → Keyboard → Input Sources, or `ibus-setup`), then switch to it with your desktop input-method shortcut (e.g. `Super+Space`) when dictating.

### Fcitx4 (`fcitx4-vinput`)

```bash
fcitx -r
```

Fcitx4 automatically loads the global `fcitx-vinput` module addon across all active Fcitx4 input methods (no input-method switching needed).

## Key bindings

| Key | Default | Function |
|-----|---------|----------|
| Trigger Key | `Alt_R` | Tap (< 200ms) to toggle recording; hold (>= 200ms) to push-to-talk |
| Command Key | `Control_R` | Hold after selecting text to rewrite with voice command |
| Menu / Palette Key | `Shift_R` | Fcitx5: unified command palette (`/model`, `/asr`, `/scene`, `/proc`); Fcitx4 & IBus: scene selection menu |

## Documentation

For ASR configuration, scenes & LLM setup, CLI reference, and registry contribution guide, see the [documentation site](https://vinput-universe.github.io/).

## License

[GPL-3.0](LICENSE)

## Contributors

<a href="https://github.com/vinput-universe/vinput/graphs/contributors">
  <img src="https://contrib.rocks/image?repo=vinput-universe/vinput" />
</a>

## Sponsor

If this project has been helpful to you, feel free to support it.

<img src="https://raw.githubusercontent.com/xifan2333/xifan2333/main/assets/donate.png" alt="Donate" width="300" />
