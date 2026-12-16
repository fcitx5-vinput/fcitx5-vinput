#include "ibus/input/key_handler.h"

#include <chrono>
#include <glib.h>
#include <ibus.h>

#include "common/dbus/dbus_interface.h"
#include "common/frontend/tap_hold.h"

#include "ibus/config/ibus_config.h"
#include "ibus/core/engine_state.h"
#include "ibus/menu/menu_view.h"

namespace vinput::ibus {

namespace {

using vinput::dbus::Status;
using vinput::frontend::EvaluateTapHoldTiming;
using vinput::frontend::TapHoldAction;
using vinput::frontend::TriggerMode;

gboolean HandleVoiceHotkeyPress(IBusEngine* engine, EngineState* state, ActiveHotkey hotkey,
                                guint keyval) {
  if (state->hotkey_held) {
    return TRUE;
  }
  if (state->status == Status::Starting || state->status == Status::Recording) {
    if (state->active_hotkey == hotkey || state->active_hotkey == ActiveHotkey::None) {
      StopCurrentRecording(engine, state);
    }
    return TRUE;
  }
  if (IsActiveStatus(state->status)) {
    return TRUE;
  }
  if (state->config.trigger_mode == TriggerMode::Tap) {
    state->hotkey_held = true;
    state->tap_pending_start = true;
    state->active_hotkey = hotkey;
    state->active_hotkey_val = keyval;
    return TRUE;
  }
  state->hotkey_held = true;
  state->active_hotkey = hotkey;
  state->active_hotkey_val = keyval;
  state->press_time = SteadyClock::now();
  StartNewRecording(engine, state, hotkey);
  return TRUE;
}

gboolean HandleVoiceHotkeyRelease(IBusEngine* engine, EngineState* state, ActiveHotkey hotkey) {
  if (!state->hotkey_held || state->active_hotkey != hotkey) {
    return FALSE;
  }
  state->hotkey_held = false;
  if (state->tap_pending_start) {
    state->tap_pending_start = false;
    StartNewRecording(engine, state, hotkey);
    return TRUE;
  }
  const auto held =
      std::chrono::duration_cast<std::chrono::milliseconds>(SteadyClock::now() - state->press_time);
  const TapHoldAction action = EvaluateTapHoldTiming(state->config.trigger_mode, held);
  if (action == TapHoldAction::HoldStop &&
      (state->status == Status::Starting || state->status == Status::Recording)) {
    StopCurrentRecording(engine, state);
  }
  return TRUE;
}

gboolean HandleMenuHotkey(IBusEngine* engine, EngineState* state, guint keyval, guint modifiers,
                          gboolean is_release) {
  if (is_release == FALSE) {
    if (IsPureModifierPress(keyval, modifiers)) {
      state->menu_key_pending = !IsActiveStatus(state->status);
      return FALSE;
    }
    if (!IsActiveStatus(state->status)) {
      OpenPaletteMenu(engine, state);
      return TRUE;
    }
    return FALSE;
  }
  if (state->menu_key_pending && !IsActiveStatus(state->status)) {
    state->menu_key_pending = false;
    OpenPaletteMenu(engine, state);
    return TRUE;
  }
  state->menu_key_pending = false;
  return FALSE;
}

gboolean HandleVoiceHotkeyEvent(IBusEngine* engine, EngineState* state, ActiveHotkey hotkey,
                                guint keyval, gboolean is_release) {
  if (is_release == FALSE) {
    return HandleVoiceHotkeyPress(engine, state, hotkey, keyval);
  }
  return HandleVoiceHotkeyRelease(engine, state, hotkey);
}

gboolean HandleSessionControlKey(IBusEngine* engine, EngineState* state, guint keyval) {
  if (keyval == IBUS_KEY_Escape && (IsActiveStatus(state->status) || state->hotkey_held)) {
    CancelActiveSession(engine, state, false, true);
    return TRUE;
  }
  if (state->hotkey_held) {
    CancelActiveSession(engine, state, false, false);
    return FALSE;
  }
  if ((keyval == IBUS_KEY_Return || keyval == IBUS_KEY_KP_Enter) && !state->command_mode &&
      state->status == Status::Postprocessing) {
    CancelActiveSession(engine, state, true, true);
    return TRUE;
  }
  return FALSE;
}

} // namespace

gboolean ProcessEngineKeyEvent(IBusEngine* engine, EngineState* state, guint keyval,
                               guint modifiers) {
  if (state == nullptr) {
    return FALSE;
  }
  const gboolean is_release = (modifiers & IBUS_RELEASE_MASK) != 0 ? TRUE : FALSE;

  if (state->menu_mode != MenuMode::None) {
    return HandleMenuKeyEvent(engine, state, keyval, modifiers, is_release);
  }

  if (MatchesHotkey(keyval, modifiers, state->config.menu_keys, is_release != FALSE)) {
    return HandleMenuHotkey(engine, state, keyval, modifiers, is_release);
  }
  state->menu_key_pending = false;

  if (is_release != FALSE && state->hotkey_held && keyval == state->active_hotkey_val) {
    return HandleVoiceHotkeyRelease(engine, state, state->active_hotkey);
  }
  if (MatchesHotkey(keyval, modifiers, state->config.trigger_keys, is_release != FALSE)) {
    return HandleVoiceHotkeyEvent(engine, state, ActiveHotkey::Trigger, keyval, is_release);
  }
  if (MatchesHotkey(keyval, modifiers, state->config.command_keys, is_release != FALSE)) {
    return HandleVoiceHotkeyEvent(engine, state, ActiveHotkey::Command, keyval, is_release);
  }

  return is_release == FALSE ? HandleSessionControlKey(engine, state, keyval) : FALSE;
}

} // namespace vinput::ibus
