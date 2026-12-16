#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fcitx-config/hotkey.h>
#include <fcitx/candidate.h>
#include <fcitx/fcitx.h>
#include <fcitx/frontend.h>
#include <fcitx/hook.h>
#include <fcitx/ime.h>
#include <fcitx/instance.h>
#include <fcitx/keys.h>
#include <fcitx/module.h>
#include <fcitx/ui.h>
#include <fmt/printf.h>
#include <memory>
#include <poll.h>
#include <string>
#include <sys/select.h>
#include <vector>

#include "common/asr/recognition_result.h"
#include "common/config/core_config.h"
#include "common/dbus/dbus_interface.h"
#include "common/i18n.h"

#include "fcitx4/dbus_client.h"
#include "fcitx4/fcitx4_config.h"
#include "fcitx4/palette.h"

namespace {

using SteadyClock = std::chrono::steady_clock;
using vinput::dbus::Status;
using vinput::fcitx4::EvaluateTapHoldTiming;
using vinput::fcitx4::IsModifierKeySym;
using vinput::fcitx4::IsPureModifierPress;
using vinput::fcitx4::MatchesHotkey;
using vinput::fcitx4::PaletteState;
using vinput::fcitx4::TapHoldAction;
using vinput::fcitx4::TriggerMode;
using vinput::fcitx4::VinputConfig;

constexpr int kMenuPageSize = 9;

enum class ActiveHotkey : std::uint8_t { None, Trigger, Command };
enum class MenuMode : std::uint8_t { None, Palette, Result };

struct VinputModule {
  FcitxInstance* instance = nullptr;
  VinputConfig config{};
  std::unique_ptr<vinput::fcitx4::DbusClient> dbus_client;
  PaletteState palette;
  std::vector<vinput::result::Candidate> result_candidates;
  std::string active_scene;
  Status status = Status::Idle;
  ActiveHotkey active_hotkey = ActiveHotkey::None;
  FcitxKeySym active_hotkey_sym = FcitxKey_None;
  MenuMode menu_mode = MenuMode::None;
  SteadyClock::time_point press_time{};
  bool hotkey_held = false;
  bool tap_pending_start = false;
  bool command_mode = false;
  bool expecting_result = false;
  bool owns_session = false;
  bool menu_key_pending = false;
  std::uint32_t pending_cancel_idle = 0;
  uint64_t dbus_timeout_id = 0;
};

bool IsActiveStatus(Status status) {
  return status != Status::Idle && status != Status::Error;
}

const char* StatusPreeditText(Status status, bool command_mode) {
  switch (status) {
  case Status::Starting:
    return _("... Starting ...");
  case Status::Recording:
    return command_mode ? _("... Commanding ...") : _("... Recording ...");
  case Status::Stopping:
  case Status::Inferring:
    return _("... Recognizing ...");
  case Status::Postprocessing:
    return command_mode ? _("... Applying command ... (Esc: Cancel)")
                        : _("... Postprocessing ... (Enter: Use raw ASR text, Esc: Cancel)");
  case Status::Idle:
  case Status::Error:
    return "";
  }
  return "";
}

const char* Utf8OffsetToPointer(const char* text, unsigned int char_offset) {
  const char* p = text;
  unsigned int count = 0;
  while (*p != '\0' && count < char_offset) {
    ++p;
    while ((*p != '\0') && ((static_cast<unsigned char>(*p) & 0xC0U) == 0x80U)) {
      ++p;
    }
    ++count;
  }
  return p;
}

std::string ExtractSelectedText(FcitxInstance* instance) {
  FcitxInputContext* ic = FcitxInstanceGetCurrentIC(instance);
  if (!ic) {
    return {};
  }
  char* raw_str = nullptr;
  unsigned int cursor = 0;
  unsigned int anchor = 0;
  if (!FcitxInstanceGetSurroundingText(instance, ic, &raw_str, &cursor, &anchor)) {
    return {};
  }
  std::unique_ptr<char, decltype(&std::free)> owned(raw_str, &std::free);
  if (!owned || cursor == anchor) {
    return {};
  }
  const unsigned int start_char = std::min(cursor, anchor);
  const unsigned int end_char = std::max(cursor, anchor);
  const char* start_ptr = Utf8OffsetToPointer(owned.get(), start_char);
  const char* end_ptr = Utf8OffsetToPointer(owned.get(), end_char);
  if (end_ptr <= start_ptr) {
    return {};
  }
  return std::string(start_ptr, static_cast<std::size_t>(end_ptr - start_ptr));
}

void UpdatePreedit(FcitxInstance* instance, const std::string& text) {
  FcitxInputState* input = FcitxInstanceGetInputState(instance);
  if (!input) {
    return;
  }
  FcitxInstanceCleanInputWindowUp(instance);
  FcitxInputContext* ic = FcitxInstanceGetCurrentIC(instance);
  if (!text.empty()) {
    FcitxMessages* preedit = (ic && FcitxInstanceICSupportPreedit(instance, ic))
                                 ? FcitxInputStateGetClientPreedit(input)
                                 : FcitxInputStateGetAuxUp(input);
    const char* raw = text.c_str();
    FcitxMessagesAddMessageVStringAtLast(preedit, MSG_TIPS, 1, &raw);
  }
  if (ic) {
    FcitxInstanceUpdatePreedit(instance, ic);
  }
  FcitxUIUpdateInputWindow(instance);
}

void CommitText(FcitxInstance* instance, const std::string& text) {
  FcitxInstanceCleanInputWindow(instance);
  FcitxInputContext* ic = FcitxInstanceGetCurrentIC(instance);
  if (ic) {
    FcitxInstanceUpdatePreedit(instance, ic);
    if (!text.empty()) {
      FcitxInstanceCommitString(instance, ic, text.c_str());
    }
  }
  FcitxUIUpdateInputWindow(instance);
}

void CloseMenu(VinputModule* mod) {
  if (!mod || mod->menu_mode == MenuMode::None) {
    return;
  }
  mod->menu_mode = MenuMode::None;
  mod->menu_key_pending = false;
  mod->palette.Clear();
  mod->result_candidates.clear();
  FcitxInstanceCleanInputWindow(mod->instance);
  FcitxUIUpdateInputWindow(mod->instance);
}

void RebuildPaletteMenu(VinputModule* mod);

std::size_t ParseIndexPriv(const void* priv, std::size_t limit) {
  if (!priv) {
    return limit;
  }
  char* end = nullptr;
  const unsigned long idx = std::strtoul(static_cast<const char*>(priv), &end, 10);
  if (!end || *end != '\0' || idx >= limit) {
    return limit;
  }
  return static_cast<std::size_t>(idx);
}

INPUT_RETURN_VALUE OnPaletteCandidateCommit(void* arg, FcitxCandidateWord* cand_word) {
  auto* mod = static_cast<VinputModule*>(arg);
  if (!mod || !cand_word) {
    return IRV_DO_NOTHING;
  }
  const std::size_t idx = ParseIndexPriv(cand_word->priv, mod->palette.VisibleCount());
  if (idx >= mod->palette.VisibleCount()) {
    return IRV_DO_NOTHING;
  }
  const auto res = mod->palette.ExecuteVisible(idx, mod->dbus_client.get());
  if (!res.updated_scene.empty()) {
    mod->active_scene = res.updated_scene;
  }
  if (!res.close_menu) {
    mod->palette.SetQuery(res.next_query);
    RebuildPaletteMenu(mod);
    return IRV_FLAG_UPDATE_INPUT_WINDOW;
  }
  CloseMenu(mod);
  if (res.is_error && !res.message.empty()) {
    UpdatePreedit(mod->instance, res.message);
  }
  return IRV_DO_NOTHING;
}

INPUT_RETURN_VALUE OnResultCandidateCommit(void* arg, FcitxCandidateWord* cand_word) {
  auto* mod = static_cast<VinputModule*>(arg);
  if (!mod || !cand_word) {
    return IRV_DO_NOTHING;
  }
  const std::size_t idx = ParseIndexPriv(cand_word->priv, mod->result_candidates.size());
  if (idx >= mod->result_candidates.size()) {
    return IRV_DO_NOTHING;
  }
  const std::string chosen_text = mod->result_candidates[idx].text;
  CloseMenu(mod);
  CommitText(mod->instance, chosen_text);
  return IRV_DO_NOTHING;
}

FcitxCandidateWordList* PrepareVerticalCandidateList(FcitxInstance* instance) {
  FcitxInstanceCleanInputWindow(instance);
  FcitxInputState* input = FcitxInstanceGetInputState(instance);
  FcitxCandidateWordList* cand_list = FcitxInputStateGetCandidateList(input);
  FcitxCandidateWordSetLayoutHint(cand_list, CLH_Vertical);
  FcitxCandidateWordSetPageSize(cand_list, kMenuPageSize);
  FcitxCandidateWordSetChooseAndModifier(cand_list, DIGIT_STR_CHOOSE, FcitxKeyState_None);
  FcitxCandidateWordSetOverrideDefaultHighlight(cand_list, false);
  return cand_list;
}

void AppendCandidateWord(FcitxCandidateWordList* cand_list, VinputModule* mod, std::size_t index,
                         const std::string& text, const std::string& extra, bool highlight,
                         FcitxCandidateWordCommitCallback cb) {
  FcitxCandidateWord word{};
  word.strWord = strdup(text.c_str());
  word.strExtra = extra.empty() ? nullptr : strdup(("  " + extra).c_str());
  word.callback = cb;
  word.wordType = highlight ? MSG_FIRSTCAND : MSG_OTHER;
  word.extraType = MSG_TIPS;
  word.owner = mod;
  const std::string idx_str = std::to_string(index);
  word.priv = strdup(idx_str.c_str());
  FcitxCandidateWordAppend(cand_list, &word);
}

void SetAuxUpTitle(FcitxInstance* instance, const std::string& title) {
  FcitxInputState* input = FcitxInstanceGetInputState(instance);
  FcitxMessages* aux_up = FcitxInputStateGetAuxUp(input);
  const char* raw = title.c_str();
  FcitxMessagesAddMessageVStringAtLast(aux_up, MSG_TIPS, 1, &raw);
}

void RebuildPaletteMenu(VinputModule* mod) {
  if (!mod) {
    return;
  }
  FcitxCandidateWordList* cand_list = PrepareVerticalCandidateList(mod->instance);
  const std::size_t count = mod->palette.VisibleCount();
  const int focus_index = mod->palette.ActiveVisibleIndex();

  for (std::size_t i = 0; i < count; ++i) {
    const auto* item = mod->palette.VisibleItem(i);
    if (!item) {
      continue;
    }
    AppendCandidateWord(cand_list, mod, i, item->text, item->extra,
                        static_cast<int>(i) == focus_index, OnPaletteCandidateCommit);
  }
  if (count > 0) {
    FcitxCandidateWordSetFocus(cand_list, focus_index);
  }

  std::string title = mod->palette.MenuTitle();
  if (!mod->palette.Query().empty()) {
    title += " [" + mod->palette.Query() + "]";
  }
  SetAuxUpTitle(mod->instance, title);
  mod->menu_mode = MenuMode::Palette;
  FcitxUIUpdateInputWindow(mod->instance);
}

void OpenPaletteMenu(VinputModule* mod) {
  if (!mod) {
    return;
  }
  mod->palette.SetQuery({});
  mod->palette.Reload(nullptr);
  RebuildPaletteMenu(mod);
  if (mod->dbus_client) {
    mod->dbus_client->QueryClientStatuses();
  }
}

void HandleClientStatuses(VinputModule* mod,
                          const std::vector<vinput::dbus::ClientStatus>& statuses) {
  if (!mod || mod->menu_mode != MenuMode::Palette) {
    return;
  }
  mod->palette.Reload(&statuses);
  RebuildPaletteMenu(mod);
}

void OpenResultMenu(VinputModule* mod, const vinput::result::Payload& payload) {
  if (!mod) {
    return;
  }
  mod->result_candidates = payload.candidates;
  FcitxCandidateWordList* cand_list = PrepareVerticalCandidateList(mod->instance);
  for (std::size_t i = 0; i < mod->result_candidates.size(); ++i) {
    const auto& cand = mod->result_candidates[i];
    std::string extra;
    if (cand.source == vinput::result::kSourceRaw) {
      extra = _("Original");
    } else if (cand.source == vinput::result::kSourceAsr) {
      extra = _("Voice Command");
    }
    AppendCandidateWord(cand_list, mod, i, cand.text, extra, i == 0, OnResultCandidateCommit);
  }
  FcitxCandidateWordSetFocus(cand_list, 0);

  SetAuxUpTitle(mod->instance,
                fmt::sprintf(_("Choose Result (%zu)"), mod->result_candidates.size()));
  mod->menu_mode = MenuMode::Result;
  FcitxUIUpdateInputWindow(mod->instance);
}

void MoveMenuCursor(FcitxCandidateWordList* cand_list, bool forward) {
  FcitxCandidateWord* current = FcitxCandidateWordGetFocus(cand_list, true);
  FcitxCandidateWord* next = forward ? FcitxCandidateWordGetNext(cand_list, current)
                                     : FcitxCandidateWordGetPrev(cand_list, current);
  if (!next) {
    next = forward ? FcitxCandidateWordGetFirst(cand_list) : FcitxCandidateWordGetLast(cand_list);
  }
  if (next) {
    FcitxCandidateWordSetType(next, MSG_FIRSTCAND);
    FcitxCandidateWordSetFocus(cand_list, FcitxCandidateWordGetIndex(cand_list, next));
  }
}

void FlipMenuPage(FcitxCandidateWordList* cand_list, bool next_page) {
  const boolean moved =
      next_page ? FcitxCandidateWordGoNextPage(cand_list) : FcitxCandidateWordGoPrevPage(cand_list);
  if (!moved) {
    return;
  }
  (void)FcitxCandidateWordGetFocus(cand_list, true);
  FcitxCandidateWord* first = FcitxCandidateWordGetCurrentWindow(cand_list);
  if (first) {
    FcitxCandidateWordSetType(first, MSG_FIRSTCAND);
  }
}

bool HandlePaletteTextKey(VinputModule* mod, FcitxKeySym sym, unsigned int state) {
  if (sym == FcitxKey_BackSpace) {
    if (!mod->palette.Query().empty()) {
      std::string next = mod->palette.Query();
      vinput::fcitx4::PopLastUtf8Char(&next);
      mod->palette.SetQuery(std::move(next));
      RebuildPaletteMenu(mod);
    }
    return true;
  }
  const unsigned int mods = state & (FcitxKeyState_Ctrl | FcitxKeyState_Alt | FcitxKeyState_Super);
  if (mods != 0 || IsModifierKeySym(sym)) {
    return false;
  }
  const std::uint32_t cp = FcitxKeySymToUnicode(sym);
  if (cp < 0x20U || cp == 0x7FU) {
    return false;
  }
  std::string next = mod->palette.Query();
  vinput::fcitx4::AppendCodepointUtf8(cp, &next);
  mod->palette.SetQuery(std::move(next));
  RebuildPaletteMenu(mod);
  return true;
}

boolean HandleMenuNavKey(VinputModule* mod, FcitxCandidateWordList* cand_list, FcitxKeySym sym,
                         unsigned int state, INPUT_RETURN_VALUE* ret_val) {
  if (sym == FcitxKey_Up || sym == FcitxKey_Down) {
    MoveMenuCursor(cand_list, sym == FcitxKey_Down);
    *ret_val = IRV_FLAG_UPDATE_INPUT_WINDOW;
    return true;
  }
  if (MatchesHotkey(sym, state, mod->config.page_prev_key, false) ||
      MatchesHotkey(sym, state, mod->config.page_next_key, false)) {
    FlipMenuPage(cand_list, MatchesHotkey(sym, state, mod->config.page_next_key, false));
    *ret_val = IRV_FLAG_UPDATE_INPUT_WINDOW;
    return true;
  }
  if (sym == FcitxKey_Return || sym == FcitxKey_KP_Enter) {
    FcitxCandidateWord* focused = FcitxCandidateWordGetFocus(cand_list, false);
    if (focused) {
      *ret_val = FcitxCandidateWordChooseByTotalIndex(
          cand_list, FcitxCandidateWordGetIndex(cand_list, focused));
    }
    return true;
  }
  const int chosen = FcitxCandidateWordCheckChooseKey(cand_list, sym, state);
  if (chosen >= 0) {
    *ret_val = FcitxCandidateWordChooseByIndex(cand_list, chosen);
    return true;
  }
  return false;
}

boolean HandleMenuKey(VinputModule* mod, FcitxKeySym sym, unsigned int state,
                      INPUT_RETURN_VALUE* ret_val) {
  FcitxInputState* input = FcitxInstanceGetInputState(mod->instance);
  FcitxCandidateWordList* cand_list = FcitxInputStateGetCandidateList(input);
  *ret_val = IRV_DO_NOTHING;

  if (MatchesHotkey(sym, state, mod->config.menu_key, false)) {
    if (IsPureModifierPress(sym, state)) {
      mod->menu_key_pending = true;
      return false;
    }
    CloseMenu(mod);
    return true;
  }
  mod->menu_key_pending = false;

  if (sym == FcitxKey_Escape) {
    if (mod->menu_mode == MenuMode::Palette && !mod->palette.Query().empty()) {
      mod->palette.SetQuery({});
      RebuildPaletteMenu(mod);
      return true;
    }
    CloseMenu(mod);
    return true;
  }
  if (HandleMenuNavKey(mod, cand_list, sym, state, ret_val)) {
    return true;
  }
  if (mod->menu_mode == MenuMode::Palette) {
    HandlePaletteTextKey(mod, sym, state);
  }
  return true;
}

void HandleStatusChanged(VinputModule* mod, Status status) {
  if (!mod) {
    return;
  }
  if (status == Status::Idle && mod->pending_cancel_idle > 0) {
    --mod->pending_cancel_idle;
    if (mod->owns_session || mod->hotkey_held) {
      return;
    }
  }
  if (IsActiveStatus(status)) {
    mod->pending_cancel_idle = 0;
  }
  mod->status = status;
  if (!IsActiveStatus(status)) {
    if (!mod->tap_pending_start) {
      mod->hotkey_held = false;
      mod->active_hotkey = ActiveHotkey::None;
      mod->active_hotkey_sym = FcitxKey_None;
    }
    mod->command_mode = false;
    mod->owns_session = false;
  }
  if (mod->menu_mode == MenuMode::None && (mod->owns_session || !IsActiveStatus(status))) {
    UpdatePreedit(mod->instance, StatusPreeditText(status, mod->command_mode));
  }
}

void HandleRecognitionPartial(VinputModule* mod, const std::string& text) {
  if (!mod || mod->menu_mode != MenuMode::None || !mod->owns_session ||
      !IsActiveStatus(mod->status) || text.empty()) {
    return;
  }
  UpdatePreedit(mod->instance,
                vinput::fcitx4::FoldStreamingText(text, mod->config.max_streaming_display_width));
}

void HandleRecognitionResult(VinputModule* mod, const std::string& payload) {
  if (!mod) {
    return;
  }
  const bool should_commit = mod->expecting_result;
  mod->hotkey_held = false;
  mod->tap_pending_start = false;
  mod->active_hotkey = ActiveHotkey::None;
  mod->active_hotkey_sym = FcitxKey_None;
  mod->command_mode = false;
  mod->expecting_result = false;
  mod->owns_session = false;
  mod->status = Status::Idle;
  if (!should_commit) {
    return;
  }
  const auto parsed = vinput::result::Parse(payload);
  if (parsed.candidates.size() > 1) {
    OpenResultMenu(mod, parsed);
    return;
  }
  CommitText(mod->instance, parsed.commitText);
}

void HandleDaemonError(VinputModule* mod, const std::string& message) {
  if (!mod) {
    return;
  }
  mod->hotkey_held = false;
  mod->tap_pending_start = false;
  mod->active_hotkey = ActiveHotkey::None;
  mod->active_hotkey_sym = FcitxKey_None;
  mod->command_mode = false;
  mod->expecting_result = false;
  mod->owns_session = false;
  mod->pending_cancel_idle = 0;
  mod->status = Status::Error;
  if (mod->menu_mode == MenuMode::None) {
    UpdatePreedit(mod->instance,
                  message.empty() ? _("Voice input daemon is unavailable.") : message);
  }
}

void CancelActiveSession(VinputModule* mod, bool commit_raw_text, bool force_cancel_daemon) {
  if (!mod) {
    return;
  }
  mod->menu_key_pending = false;
  mod->tap_pending_start = false;
  CloseMenu(mod);
  const bool owns_active = mod->owns_session || mod->hotkey_held;
  if (!commit_raw_text) {
    mod->expecting_result = false;
    UpdatePreedit(mod->instance, {});
  }
  if ((owns_active || force_cancel_daemon) && (IsActiveStatus(mod->status) || mod->hotkey_held)) {
    mod->hotkey_held = false;
    mod->active_hotkey = ActiveHotkey::None;
    mod->active_hotkey_sym = FcitxKey_None;
    mod->command_mode = false;
    mod->owns_session = commit_raw_text;
    mod->expecting_result = commit_raw_text;
    mod->status = Status::Idle;
    if (mod->dbus_client) {
      ++mod->pending_cancel_idle;
      mod->dbus_client->CancelOperation(commit_raw_text);
    }
  }
}

void StartNewRecording(VinputModule* mod, ActiveHotkey hotkey) {
  mod->command_mode = (hotkey == ActiveHotkey::Command);
  mod->expecting_result = true;
  mod->owns_session = true;
  mod->status = Status::Starting;
  mod->active_scene = LoadCoreConfig().scenes.activeScene;
  UpdatePreedit(mod->instance, StatusPreeditText(Status::Starting, mod->command_mode));
  if (mod->command_mode) {
    mod->dbus_client->StartCommandRecording(ExtractSelectedText(mod->instance));
  } else {
    mod->dbus_client->StartRecording();
  }
}

void StopCurrentRecording(VinputModule* mod) {
  if (!mod || !mod->dbus_client) {
    return;
  }
  mod->status = Status::Stopping;
  UpdatePreedit(mod->instance, StatusPreeditText(Status::Stopping, mod->command_mode));
  mod->dbus_client->StopRecording(mod->active_scene);
}

boolean HandleVoiceKeyPress(VinputModule* mod, ActiveHotkey hotkey, FcitxKeySym sym,
                            unsigned int state, INPUT_RETURN_VALUE* ret_val) {
  if (!mod || !mod->dbus_client) {
    return false;
  }
  if (mod->hotkey_held) {
    *ret_val = IRV_DO_NOTHING;
    return true;
  }
  if (mod->status == Status::Starting || mod->status == Status::Recording) {
    if (mod->active_hotkey == hotkey) {
      StopCurrentRecording(mod);
    }
    *ret_val = IRV_DO_NOTHING;
    return true;
  }
  if (!IsActiveStatus(mod->status)) {
    mod->hotkey_held = true;
    mod->active_hotkey = hotkey;
    mod->active_hotkey_sym = sym;
    mod->press_time = SteadyClock::now();
    if (mod->config.Mode() == TriggerMode::Tap) {
      mod->tap_pending_start = true;
      if (IsPureModifierPress(sym, state)) {
        return false;
      }
      *ret_val = IRV_DO_NOTHING;
      return true;
    }
    StartNewRecording(mod, hotkey);
  }
  *ret_val = IRV_DO_NOTHING;
  return true;
}

boolean HandleVoiceKeyRelease(VinputModule* mod, ActiveHotkey hotkey, INPUT_RETURN_VALUE* ret_val) {
  if (!mod || !mod->hotkey_held || mod->active_hotkey != hotkey) {
    return false;
  }
  mod->hotkey_held = false;
  mod->active_hotkey_sym = FcitxKey_None;
  const bool start_on_tap = mod->tap_pending_start;
  mod->tap_pending_start = false;

  const auto action =
      EvaluateTapHoldTiming(mod->config.Mode(), SteadyClock::now() - mod->press_time);
  if (action == TapHoldAction::TapToggle && start_on_tap && !IsActiveStatus(mod->status)) {
    StartNewRecording(mod, hotkey);
  } else if (action == TapHoldAction::HoldStop &&
             (mod->status == Status::Starting || mod->status == Status::Recording)) {
    StopCurrentRecording(mod);
  }
  *ret_val = IRV_DO_NOTHING;
  return true;
}

boolean HandleMenuTriggerPress(VinputModule* mod, FcitxKeySym sym, unsigned int state,
                               INPUT_RETURN_VALUE* ret_val) {
  if (IsPureModifierPress(sym, state)) {
    mod->menu_key_pending = !IsActiveStatus(mod->status);
    return false;
  }
  if (!IsActiveStatus(mod->status)) {
    OpenPaletteMenu(mod);
    *ret_val = IRV_DO_NOTHING;
    return true;
  }
  return false;
}

boolean HandleSessionInterruptKey(VinputModule* mod, FcitxKeySym sym, INPUT_RETURN_VALUE* ret_val) {
  if (mod->tap_pending_start) {
    mod->hotkey_held = false;
    mod->tap_pending_start = false;
    mod->active_hotkey = ActiveHotkey::None;
    mod->active_hotkey_sym = FcitxKey_None;
    return false;
  }
  if (sym == FcitxKey_Escape && (mod->owns_session || mod->hotkey_held)) {
    CancelActiveSession(mod, false, true);
    *ret_val = IRV_DO_NOTHING;
    return true;
  }
  if (mod->hotkey_held) {
    CancelActiveSession(mod, false, true);
    return false;
  }
  if ((sym == FcitxKey_Return || sym == FcitxKey_KP_Enter) && mod->owns_session &&
      !mod->command_mode && mod->status == Status::Postprocessing) {
    CancelActiveSession(mod, true, true);
    *ret_val = IRV_DO_NOTHING;
    return true;
  }
  return false;
}

boolean OnPreInputFilter(void* arg, FcitxKeySym sym, unsigned int state,
                         INPUT_RETURN_VALUE* ret_val) {
  auto* mod = static_cast<VinputModule*>(arg);
  if (!mod) {
    return false;
  }
  if (mod->menu_mode != MenuMode::None) {
    return HandleMenuKey(mod, sym, state, ret_val);
  }
  if (MatchesHotkey(sym, state, mod->config.menu_key, false)) {
    return HandleMenuTriggerPress(mod, sym, state, ret_val);
  }
  mod->menu_key_pending = false;

  if (MatchesHotkey(sym, state, mod->config.trigger_key, false)) {
    return HandleVoiceKeyPress(mod, ActiveHotkey::Trigger, sym, state, ret_val);
  }
  if (MatchesHotkey(sym, state, mod->config.command_key, false)) {
    return HandleVoiceKeyPress(mod, ActiveHotkey::Command, sym, state, ret_val);
  }
  return HandleSessionInterruptKey(mod, sym, ret_val);
}

boolean OnPreReleaseInputFilter(void* arg, FcitxKeySym sym, unsigned int state,
                                INPUT_RETURN_VALUE* ret_val) {
  auto* mod = static_cast<VinputModule*>(arg);
  if (!mod) {
    return false;
  }
  if (mod->menu_mode != MenuMode::None) {
    if (mod->menu_key_pending && MatchesHotkey(sym, state, mod->config.menu_key, true)) {
      CloseMenu(mod);
      *ret_val = IRV_DO_NOTHING;
      return true;
    }
    return false;
  }
  if (MatchesHotkey(sym, state, mod->config.menu_key, true)) {
    if (mod->menu_key_pending && !IsActiveStatus(mod->status)) {
      mod->menu_key_pending = false;
      OpenPaletteMenu(mod);
      *ret_val = IRV_DO_NOTHING;
      return true;
    }
    mod->menu_key_pending = false;
    return false;
  }
  if (mod->hotkey_held && mod->active_hotkey_sym != FcitxKey_None &&
      sym == mod->active_hotkey_sym) {
    return HandleVoiceKeyRelease(mod, mod->active_hotkey, ret_val);
  }
  if (MatchesHotkey(sym, state, mod->config.trigger_key, true)) {
    return HandleVoiceKeyRelease(mod, ActiveHotkey::Trigger, ret_val);
  }
  if (MatchesHotkey(sym, state, mod->config.command_key, true)) {
    return HandleVoiceKeyRelease(mod, ActiveHotkey::Command, ret_val);
  }
  return false;
}

void OnResetOrUnfocus(void* arg) {
  CancelActiveSession(static_cast<VinputModule*>(arg), false, false);
}

void OnFocusIn(void* arg) {
  auto* mod = static_cast<VinputModule*>(arg);
  if (!mod) {
    return;
  }
  mod->active_scene = LoadCoreConfig().scenes.activeScene;
  if (mod->dbus_client) {
    mod->dbus_client->QueryStatus();
  }
}

void ClearDbusTimeout(VinputModule* mod) {
  if (mod && mod->dbus_timeout_id != 0) {
    FcitxInstanceRemoveTimeoutById(mod->instance, mod->dbus_timeout_id);
    mod->dbus_timeout_id = 0;
  }
}

void OnDbusTimeout(void* arg) {
  auto* mod = static_cast<VinputModule*>(arg);
  if (!mod) {
    return;
  }
  mod->dbus_timeout_id = 0;
  if (mod->dbus_client) {
    mod->dbus_client->ProcessEvents();
  }
}

void RefreshDbusTimeout(VinputModule* mod) {
  ClearDbusTimeout(mod);
  if (!mod || !mod->dbus_client) {
    return;
  }
  const auto timeout_ms = mod->dbus_client->GetTimeoutMs();
  if (timeout_ms.has_value()) {
    mod->dbus_timeout_id = FcitxInstanceAddTimeout(mod->instance, *timeout_ms, OnDbusTimeout, mod);
  }
}

void VinputSetFD(void* arg) {
  auto* mod = static_cast<VinputModule*>(arg);
  if (!mod || !mod->dbus_client) {
    return;
  }
  RefreshDbusTimeout(mod);
  const int fd = mod->dbus_client->GetFd();
  if (fd < 0 || fd >= FD_SETSIZE) {
    return;
  }
  const int events = mod->dbus_client->GetEvents();
  if ((events & POLLIN) != 0) {
    FD_SET(fd, FcitxInstanceGetReadFDSet(mod->instance));
  }
  if ((events & POLLOUT) != 0) {
    FD_SET(fd, FcitxInstanceGetWriteFDSet(mod->instance));
  }
  if (FcitxInstanceGetMaxFD(mod->instance) < fd) {
    FcitxInstanceSetMaxFD(mod->instance, fd);
  }
}

void VinputProcessEvent(void* arg) {
  auto* mod = static_cast<VinputModule*>(arg);
  if (mod && mod->dbus_client) {
    mod->dbus_client->ProcessEvents();
    RefreshDbusTimeout(mod);
  }
}

void VinputReloadConfig(void* arg) {
  auto* mod = static_cast<VinputModule*>(arg);
  if (!mod) {
    return;
  }
  vinput::fcitx4::LoadConfig(&mod->config);
}

void* VinputCreate(FcitxInstance* instance) {
  vinput::i18n::Init();
  auto* mod = new VinputModule();
  mod->instance = instance;
  vinput::fcitx4::LoadConfig(&mod->config);
  mod->active_scene = LoadCoreConfig().scenes.activeScene;

  vinput::fcitx4::DaemonCallbacks callbacks;
  callbacks.on_status_changed = [mod](Status status) { HandleStatusChanged(mod, status); };
  callbacks.on_recognition_partial = [mod](const std::string& text) {
    HandleRecognitionPartial(mod, text);
  };
  callbacks.on_recognition_result = [mod](const std::string& payload) {
    HandleRecognitionResult(mod, payload);
  };
  callbacks.on_client_statuses = [mod](const std::vector<vinput::dbus::ClientStatus>& statuses) {
    HandleClientStatuses(mod, statuses);
  };
  callbacks.on_error = [mod](const std::string& message) { HandleDaemonError(mod, message); };

  mod->dbus_client = std::make_unique<vinput::fcitx4::DbusClient>(std::move(callbacks));
  mod->dbus_client->Connect();

  FcitxKeyFilterHook press_hook{OnPreInputFilter, mod};
  FcitxInstanceRegisterPreInputFilter(instance, press_hook);

  FcitxKeyFilterHook release_hook{OnPreReleaseInputFilter, mod};
  FcitxInstanceRegisterPreReleaseInputFilter(instance, release_hook);

  FcitxIMEventHook reset_hook{OnResetOrUnfocus, mod};
  FcitxInstanceRegisterResetInputHook(instance, reset_hook);
  FcitxInstanceRegisterInputUnFocusHook(instance, reset_hook);

  FcitxIMEventHook focus_hook{OnFocusIn, mod};
  FcitxInstanceRegisterInputFocusHook(instance, focus_hook);

  return mod;
}

void VinputDestroy(void* arg) {
  auto* mod = static_cast<VinputModule*>(arg);
  ClearDbusTimeout(mod);
  delete mod;
}

} // namespace

extern "C" {
FCITX_DEFINE_PLUGIN(fcitx_vinput, module, FcitxModule) = {
    VinputCreate, VinputSetFD, VinputProcessEvent, VinputDestroy, VinputReloadConfig,
};
}
