---
title: VINPUT
section: 7
header: Vinput Manual
footer: vinput
...

# NAME
vinput - Architecture overview and concepts of Vinput voice input for Linux desktops

# DESCRIPTION
**Vinput** is an offline-capable and cloud-assisted voice input framework for Linux desktops supporting **Fcitx5**, **Fcitx4**, and **IBus**. It connects system audio capture, local or remote automatic speech recognition (ASR), and Large Language Model (LLM) post-processing into a seamless desktop typing experience.

# ARCHITECTURE

```
+-------------------------------------------------------------+
|         Input Method Frontends (Choose Any)                 |
|  +-----------------+ +-----------------+ +---------------+  |
|  |  fcitx5-vinput  | |  fcitx4-vinput  | |  ibus-vinput  |  |
|  +-----------------+ +-----------------+ +---------------+  |
+------------------------------|------------------------------+
                               | D-Bus (org.vinput.Daemon)
                               v
+-------------------------------------------------------------+
|                       vinput-daemon                         |
|  +--------------------+  +-------------------------------+  |
|  | PulseAudio Capture |  | VAD (Voice Activity Detection)|  |
|  +--------------------+  +-------------------------------+  |
|                                                             |
|  +--------------------+  +-------------------------------+  |
|  | sherpa-onnx Engine |  | Cloud ASR Provider Scripts    |  |
|  | (Offline ASR)      |  | (Doubao, Bailian, OpenAI, ...) |  |
|  +--------------------+  +-------------------------------+  |
|                                                             |
|  +-------------------------------------------------------+  |
|  | LLM Post-Processing & Scene Rewriting                 |  |
|  | (OpenAI-compatible endpoints / local adapters)        |  |
|  +-------------------------------------------------------+  |
+-------------------------------------------------------------+
```

# DEFAULT KEYBINDINGS

Keybindings can be customized in Fcitx5 Configuration → Addons → Vinput (Fcitx4 and IBus use the same default hotkeys):

**Alt_R** (Trigger Key)
:   Tap (< 200ms) to toggle recording start/stop; hold (>= 200ms) to push-to-talk (release to finish).

**Control_R** (Command Key)
:   Hold after selecting text in any application to modify or rewrite the selection using voice instructions.

**Shift_R** (Command Palette / Scene Menu Key)
:   On Fcitx5, opens the unified interactive command palette (`/model`, `/asr`, `/scene`, `/proc`) with instant global search. On Fcitx4 and IBus, opens the dictation scene selection menu.

**Page Up** / **Page Down**, **Up** / **Down**, **1**-**9**
:   Navigate and select candidate text.

# RECOGNITION PIPELINE

1. **Audio Capture**: Audio is captured from the selected PulseAudio / `pipewire-pulse` input source.
2. **VAD Trimming**: Leading and trailing silence is removed to minimize latency.
3. **ASR Inference**: Audio is transcribed by local sherpa-onnx models (offline) or external provider scripts (cloud).
4. **Scene & LLM Post-Processing**: If a non-raw scene is active, recognized text is formatted, corrected, or translated via an LLM.
5. **Text Insertion**: Results are committed into the active application through the active input method frontend.

# SEE ALSO
**vinput**(1), **vinput-daemon**(1), **vinput-gui**(1), **vinput-config**(5), **fcitx5**(1), **ibus**(1)
