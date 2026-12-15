#pragma once

#include <chrono>
#include <cstdint>
#include <fcitx-config/fcitx-config.h>
#include <fcitx-config/hotkey.h>

namespace vinput::fcitx4 {

enum class TriggerMode : int {
  Tap = 0,
  Hold = 1,
  Both = 2,
};

enum class TapHoldAction : std::uint8_t {
  HoldStop,
  TapToggle,
  BothTapLock,
};

constexpr auto kTapMaxHoldDuration = std::chrono::milliseconds(200);

struct VinputConfig {
  FcitxGenericConfig gconfig{};
  int trigger_mode = static_cast<int>(TriggerMode::Both);
  FcitxHotkey trigger_key[2]{};
  FcitxHotkey command_key[2]{};
  FcitxHotkey menu_key[2]{};
  FcitxHotkey page_prev_key[2]{};
  FcitxHotkey page_next_key[2]{};
  int max_streaming_display_width = 60;

  TriggerMode Mode() const noexcept;
};

void InitDefaultConfig(VinputConfig* cfg);
bool LoadConfig(VinputConfig* cfg);
void SaveConfig(VinputConfig* cfg);
void FreeConfig(VinputConfig* cfg);

bool IsModifierKeySym(FcitxKeySym sym) noexcept;
bool MatchesHotkey(FcitxKeySym sym, unsigned int state, const FcitxHotkey hotkeys[2],
                   bool is_release) noexcept;
bool IsPureModifierHotkey(const FcitxHotkey hotkeys[2]) noexcept;

constexpr TapHoldAction EvaluateTapHoldTiming(TriggerMode mode,
                                              std::chrono::steady_clock::duration held) noexcept {
  if (mode == TriggerMode::Hold) {
    return TapHoldAction::HoldStop;
  }
  if (mode == TriggerMode::Tap) {
    return TapHoldAction::TapToggle;
  }
  return (held < kTapMaxHoldDuration) ? TapHoldAction::BothTapLock : TapHoldAction::HoldStop;
}

} // namespace vinput::fcitx4
