#pragma once

#include <chrono>
#include <cstdint>

namespace vinput::frontend {

enum class TriggerMode : std::uint8_t {
  Tap = 0,
  Hold = 1,
  Both = 2,
};

enum class TapHoldAction : std::uint8_t {
  HoldStop,
  TapToggle,
  BothTapLock,
};

inline constexpr auto kTapMaxHoldDuration = std::chrono::milliseconds(200);

[[nodiscard]] constexpr TapHoldAction
EvaluateTapHoldTiming(TriggerMode mode, std::chrono::steady_clock::duration held) noexcept {
  switch (mode) {
  case TriggerMode::Hold:
    return TapHoldAction::HoldStop;
  case TriggerMode::Tap:
    return TapHoldAction::TapToggle;
  case TriggerMode::Both:
    return (held < kTapMaxHoldDuration) ? TapHoldAction::BothTapLock : TapHoldAction::HoldStop;
  }
  return TapHoldAction::HoldStop;
}

} // namespace vinput::frontend
