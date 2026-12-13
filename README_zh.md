<div align="center">

# Vinput

**Linux 桌面通用语音输入方案（Fcitx5 / Fcitx4 / IBus）— 本地与云端 ASR、LLM 改写、多发行版支持**

[![License](https://img.shields.io/github/license/vinput-universe/vinput)](LICENSE)
[![CI](https://github.com/vinput-universe/vinput/actions/workflows/release.yml/badge.svg)](https://github.com/vinput-universe/vinput/actions/workflows/release.yml)
[![Release](https://img.shields.io/github/v/release/vinput-universe/vinput)](https://github.com/vinput-universe/vinput/releases)
[![AUR](https://img.shields.io/aur/version/fcitx5-vinput-bin)](https://aur.archlinux.org/packages/fcitx5-vinput-bin)
[![Downloads](https://img.shields.io/github/downloads/vinput-universe/vinput/total)](https://github.com/vinput-universe/vinput/releases)

[English](README.md) | [中文](README_zh.md) | [文档站点](https://vinput-universe.github.io/zh-cn/)

https://github.com/user-attachments/assets/5a548a68-153c-4842-bab6-926f30bb720e

</div>

## 功能特性

- **多前端解耦架构** — 核心守护进程 `vinput-daemon`（D-Bus：`org.vinput.Daemon`）与输入法前端完全分离，按需选装 **Fcitx5**（`fcitx5-vinput`）、**Fcitx4**（`fcitx4-vinput`）或 **IBus**（`ibus-vinput`）
- **两种触发模式** — 短按切换录音，长按即说即停（push-to-talk）
- **本地与云端 ASR** — 离线 [sherpa-onnx](https://github.com/k2-fsa/sherpa-onnx) 模型或云端提供商（豆包、阿里百炼、ElevenLabs、OpenAI 兼容）
- **LLM 后处理** — 通过场景实现纠错、格式化、翻译
- **命令模式** — 选中文本，语音指令直接改写
- **GUI 与 CLI** — `vinput-gui`（自动适配当前桌面输入法环境）与 `vinput` CLI
- **多发行版** — Arch、Fedora、openSUSE、Ubuntu/Debian、Nix、Flatpak

## 软件包结构

Vinput 3.0 将核心运行时与输入法前端拆分为独立软件包，**无强绑定的默认前端**——按需安装 **1 个核心包** + **你使用的前端包** 即可：

| 包名 | 内容 |
|------|------|
| `vinput` | 核心包（`vinput-daemon`、`vinput` CLI、`vinput-gui` + 本地 `sherpa-onnx` 离线推理） |
| `vinput-lite` | 极简核心包（纯云端 ASR + LLM，零本地 ONNX 运行时依赖） |
| `fcitx5-vinput` | Fcitx5 输入法前端插件（`fcitx5-vinput.so`） |
| `fcitx4-vinput` | Fcitx4 全局模块前端插件（`fcitx-vinput.so`） |
| `ibus-vinput` | 轻量级 IBus 输入法引擎（`ibus-engine-vinput`） |

## 安装

### Fedora (COPR)

```bash
sudo dnf copr enable xifan/fcitx5-vinput-bin

# 安装核心包（vinput 或 vinput-lite）+ 你需要的前端包（fcitx5-vinput 或 ibus-vinput）：
sudo dnf install vinput fcitx5-vinput
# 或 IBus / Lite 组合：
sudo dnf install vinput-lite ibus-vinput
```

### openSUSE Leap

从 [GitHub Releases](https://github.com/vinput-universe/vinput/releases/latest) 下载核心 RPM（`vinput` 或 `vinput-lite`）与对应前端 RPM（`fcitx5-vinput` 或 `ibus-vinput`）：

```bash
sudo zypper install ./vinput-*.rpm ./fcitx5-vinput-*.rpm
```

### Ubuntu 24.04 (PPA)

```bash
sudo add-apt-repository ppa:xifan233/ppa
sudo apt update

# 安装核心包（vinput 或 vinput-lite）+ 你需要的前端包：
sudo apt install vinput fcitx5-vinput
# 或 IBus / Fcitx4 / Lite 组合：
sudo apt install vinput-lite ibus-vinput
sudo apt install vinput fcitx4-vinput
```

### Ubuntu / Debian（手动安装）

从 [GitHub Releases](https://github.com/vinput-universe/vinput/releases/latest) 下载核心 `.deb`（`vinput` 或 `vinput-lite`）和对应前端 `.deb`（`fcitx5-vinput` / `fcitx4-vinput` / `ibus-vinput`）：

```bash
sudo apt install ./vinput_*.deb ./fcitx5-vinput_*.deb
# 或 IBus / Fcitx4 / Lite 组合：
sudo apt install ./vinput-lite_*.deb ./ibus-vinput_*.deb
sudo apt install ./vinput_*.deb ./fcitx4-vinput_*.deb
```

### Arch Linux

从 [GitHub Releases](https://github.com/vinput-universe/vinput/releases/latest) 下载对应 `.pkg.tar.zst`（或使用 `packaging/arch/` 自行构建）：

```bash
sudo pacman -U vinput-*.pkg.tar.zst fcitx5-vinput-*.pkg.tar.zst
# 或 IBus / Lite 组合：
sudo pacman -U vinput-lite-*.pkg.tar.zst ibus-vinput-*.pkg.tar.zst
```

若在 Arch Linux 上使用 Fcitx4（需先从 AUR 安装 `fcitx`），可使用 `packaging/arch/PKGBUILD.fcitx4.in` 单独构建 `fcitx4-vinput`。

### Nix (flake)

支持 `x86_64-linux` 和 `aarch64-linux`。不设默认捆绑前端，请显式选择核心包（`vinput` 或 `vinput-lite`）和前端包（`fcitx5-vinput` 或 `ibus-vinput`）：

```nix
inputs.vinput.url = "github:vinput-universe/vinput";

# 核心包：
#   inputs.vinput.packages.${system}.vinput
#   inputs.vinput.packages.${system}.vinput-lite
# 前端包：
#   inputs.vinput.packages.${system}.fcitx5-vinput
#   inputs.vinput.packages.${system}.ibus-vinput
```

通过 [Cachix](https://fcitx5-vinput.cachix.org) 提供二进制缓存：

```nix
nixConfig = {
  extra-substituters = [ "https://fcitx5-vinput.cachix.org" ];
  extra-trusted-public-keys = [ "fcitx5-vinput.cachix.org-1:XpX3AA6+dDIX4qJhb1QM7sbTwX6/qSlGvW8Z5NK6XdU=" ];
};
```

完整 Home Manager / NixOS 示例见[安装文档](https://vinput-universe.github.io/zh-cn/install/)。

### Flatpak（Fcitx5 沙箱扩展）

```bash
flatpak remote-add --if-not-exists xifan https://xifan2333.github.io/flatpak-auto/xifan.flatpakrepo

# 完整版（带本地 sherpa-onnx 离线推理）
flatpak install https://xifan2333.github.io/flatpak-auto/refs/org.fcitx.Fcitx5.Addon.Vinput.flatpakref

# 极简 Lite 版（纯云端 ASR + LLM，零本地 ONNX 运行时）
flatpak install https://xifan2333.github.io/flatpak-auto/refs/org.fcitx.Fcitx5.Addon.Vinput.Lite.flatpakref
```

安装后需要授予额外权限并重启 Fcitx5：

```bash
flatpak override --user --socket=pulseaudio org.fcitx.Fcitx5
flatpak override --user --filesystem=xdg-config/systemd:create org.fcitx.Fcitx5
flatpak override --user --filesystem=xdg-cache org.fcitx.Fcitx5
flatpak kill org.fcitx.Fcitx5
```

### GitHub Releases

从 [GitHub Releases](https://github.com/vinput-universe/vinput/releases/latest) 下载对应安装包：

| 安装包 | 适用系统 | 说明 |
|--------|----------|------|
| `*ubuntu24.04_{amd64,arm64}.deb` | Ubuntu 24.04+、Linux Mint 22+ | glibc 2.39+、Qt 6；拆分为 `vinput`/`vinput-lite` + `fcitx5-vinput` + `fcitx4-vinput` + `ibus-vinput` |
| `*debian12_{amd64,arm64}.deb` | Debian 12+ 及基于 Debian 12 的发行版 | glibc 2.36+、Qt 6；核心包 + 3 个前端子包 |
| `*debian11_{amd64,arm64}.deb` | Debian 11、银河麒麟 V10 SP1、统信 UOS V20 等基于 glibc 2.31 的发行版 | glibc 2.31+、Qt 5（`>= 5.12`）；核心包 + 3 个前端子包 |
| `*.rpm` | Fedora 43+、openSUSE Leap 15.6+ | Qt 6；拆分为 `vinput`/`vinput-lite` + `fcitx5-vinput` + `ibus-vinput` |
| `*.pkg.tar.zst` | Arch Linux 及 Arch 系发行版 | Qt 6；拆分为 `vinput`/`vinput-lite` + `fcitx5-vinput` + `ibus-vinput` |
| `*.flatpak` | Flatpak 版 `org.fcitx.Fcitx5` 环境 | Fcitx5 沙箱扩展 |
| `vinput_*_linux_{x86_64,aarch64}_*.tar.gz` | 通用 Linux（`x86_64` / `aarch64`） | 基于 Ubuntu 24.04 基线构建 |

### 最低支持基线与源码构建

- **最低运行基线：** `glibc 2.31+`（`GLIBCXX_3.4.28+`）、`PulseAudio` 或 `pipewire-pulse`（通过 `libpulse` 接入）、`Qt 5.12+` 或 `Qt 6.x`，搭配任意受支持的输入法框架（`Fcitx5 >= 5.0.5`、`Fcitx4` 或 `IBus`）。
- **CMake 构建开关：**
  - `-DVINPUT_BUILD_CORE=ON|OFF` — 构建守护进程、CLI、GUI、数据与翻译（默认 `ON`）
  - `-DVINPUT_ENABLE_LOCAL_ASR=ON|OFF` — 启用本地 `sherpa-onnx` 运行时（默认 `ON`）
  - `-DVINPUT_BUILD_FCITX5_ADDON=ON|OFF` — 构建 Fcitx5 前端（默认 `ON`）
  - `-DVINPUT_BUILD_FCITX4_ADDON=ON|OFF` — 构建 Fcitx4 前端（默认 `OFF`）
  - `-DVINPUT_BUILD_IBUS_FRONTEND=ON|OFF` — 构建 IBus 前端（默认 `OFF`）
  - `-DVINPUT_QT_MAJOR=auto|6|5` — 指定 Qt 版本（默认 `auto`）

```bash
# 完整核心 + 全部三个前端
sudo bash scripts/build-sherpa-onnx.sh
cmake --preset release-clang-mold \
  -DVINPUT_BUILD_FCITX5_ADDON=ON \
  -DVINPUT_BUILD_FCITX4_ADDON=ON \
  -DVINPUT_BUILD_IBUS_FRONTEND=ON
cmake --build --preset release-clang-mold
sudo cmake --install build

# 仅构建 Lite 核心 + IBus 前端
cmake --preset release-clang-mold \
  -DVINPUT_ENABLE_LOCAL_ASR=OFF \
  -DVINPUT_BUILD_FCITX5_ADDON=OFF \
  -DVINPUT_BUILD_IBUS_FRONTEND=ON
cmake --build --preset release-clang-mold
sudo cmake --install build
```

## 快速开始

1. 启用并启动守护进程：

```bash
systemctl --user enable --now vinput-daemon.service
```

2. 打开 **Vinput GUI**（`vinput-gui`）→ **资源 → 模型** → 下载并激活本地 ASR 模型（或配置云端 ASR 服务商）。

3. 启用对应的输入法前端：

### Fcitx5（`fcitx5-vinput`）

```bash
fcitx5 -r
```

Fcitx5 会自动加载 `Vinput` 附加组件，所有快捷键均可在 **Fcitx5 配置 → 附加组件 → Vinput** 中自定义。

### IBus（`ibus-vinput`）

```bash
ibus restart
```

在桌面输入源设置（如 GNOME 设置 → 键盘 → 输入源，或 `ibus-setup`）中添加 **Vinput Voice Input**（`vinput`），需要语音输入时通过桌面快捷键（如 `Super+Space`）切换至该引擎即可使用。

### Fcitx4（`fcitx4-vinput`）

```bash
fcitx -r
```

Fcitx4 会自动加载全局模块 `fcitx-vinput`，在任意 Fcitx4 输入法状态下均可直接按热键触发语音输入，无需切换输入法。

## 按键说明

| 按键 | 默认 | 功能 |
|------|------|------|
| 触发键 | `Alt_R` | 短按（< 200ms）切换录音；长按（>= 200ms）即说即停 |
| 命令键 | `Control_R` | 选中文本后按住，语音指令修改选中内容 |
| 菜单 / 命令面板键 | `Shift_R` | Fcitx5：统一命令面板（`/model`、`/asr`、`/scene`、`/proc`）；Fcitx4 & IBus：场景切换菜单 |

## 文档

ASR 配置、场景与 LLM、CLI 参考和资源仓库贡献规范请查看[文档站点](https://vinput-universe.github.io/zh-cn/)。

## 许可证

[GPL-3.0](LICENSE)

## 贡献者

<a href="https://github.com/vinput-universe/vinput/graphs/contributors">
  <img src="https://contrib.rocks/image?repo=vinput-universe/vinput" />
</a>

## 赞赏

如果这个项目对你有帮助，欢迎赞赏支持。

<img src="https://raw.githubusercontent.com/xifan2333/xifan2333/main/assets/donate.png" alt="赞赏码" width="300" />
