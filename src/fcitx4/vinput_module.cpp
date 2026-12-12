#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fcitx/candidate.h>
#include <fcitx/fcitx.h>
#include <fcitx/frontend.h>
#include <fcitx/hook.h>
#include <fcitx/ime.h>
#include <fcitx/instance.h>
#include <fcitx/keys.h>
#include <fcitx/module.h>
#include <fcitx/ui.h>
#include <memory>
#include <poll.h>
#include <string>
#include <sys/select.h>
#include <vector>

#include "common/asr/recognition_result.h"
#include "common/config/core_config.h"
#include "common/dbus/dbus_interface.h"
#include "common/i18n.h"
#include "common/scene/postprocess_scene.h"

#include "fcitx4/dbus_client.h"

namespace {

using SteadyClock = std::chrono::steady_clock;
using vinput::dbus::Status;

constexpr auto kHoldThreshold = std::chrono::milliseconds(200);
constexpr int kMenuPageSize = 9;

enum class ActiveHotkey : std::uint8_t { None, Trigger, Command };

struct MenuEntry {
  std::string scene_id;
  std::string label;
};

struct VinputModule {
  FcitxInstance* instance = nullptr;
  std::unique_ptr<vinput::fcitx4::DbusClient> dbus_client;
  std::vector<MenuEntry> menu_entries;
  std::string active_scene;
  Status status = Status::Idle;
  ActiveHotkey active_hotkey = ActiveHotkey::None;
  SteadyClock::time_point press_time{};
  bool hotkey_held = false;
  bool command_mode = false;
  bool menu_open = false;
  bool expecting_result = false;
  bool owns_session = false;
  bool shift_r_pending = false;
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
  if (!mod || !mod->menu_open) {
    return;
  }
  mod->menu_open = false;
  mod->menu_entries.clear();
  FcitxInstanceCleanInputWindow(mod->instance);
  FcitxUIUpdateInputWindow(mod->instance);
}

void OpenSceneMenu(VinputModule* mod);

bool SceneExistsInConfig(const CoreConfig& config, const std::string& scene_id) {
  for (const auto& def : config.scenes.definitions) {
    if (def.id == scene_id) {
      return true;
    }
  }
  return config.scenes.definitions.empty() && scene_id == vinput::scene::kRawSceneId;
}

INPUT_RETURN_VALUE OnMenuCandidateCommit(void* arg, FcitxCandidateWord* cand_word) {
  auto* mod = static_cast<VinputModule*>(arg);
  if (!mod || !cand_word || !cand_word->priv) {
    return IRV_DO_NOTHING;
  }
  const std::string chosen_scene(static_cast<const char*>(cand_word->priv));
  CoreConfig config = LoadCoreConfig();
  if (!SceneExistsInConfig(config, chosen_scene)) {
    OpenSceneMenu(mod);
    return IRV_FLAG_UPDATE_INPUT_WINDOW;
  }
  config.scenes.activeScene = chosen_scene;
  if (!SaveCoreConfig(config)) {
    UpdatePreedit(mod->instance, _("Failed to save config."));
    return IRV_DO_NOTHING;
  }
  mod->active_scene = config.scenes.activeScene;
  CloseMenu(mod);
  return IRV_DO_NOTHING;
}

void OpenSceneMenu(VinputModule* mod) {
  if (!mod) {
    return;
  }
  CoreConfig config = LoadCoreConfig();
  mod->active_scene = config.scenes.activeScene;
  mod->menu_entries.clear();
  for (const auto& def : config.scenes.definitions) {
    const std::string label = def.label.empty() ? def.id : def.label;
    mod->menu_entries.push_back({def.id, label});
  }
  if (mod->menu_entries.empty()) {
    mod->menu_entries.push_back({std::string(vinput::scene::kRawSceneId), _("Raw")});
  }

  FcitxInstanceCleanInputWindow(mod->instance);
  FcitxInputState* input = FcitxInstanceGetInputState(mod->instance);
  FcitxCandidateWordList* cand_list = FcitxInputStateGetCandidateList(input);
  FcitxCandidateWordSetLayoutHint(cand_list, CLH_Vertical);
  FcitxCandidateWordSetPageSize(cand_list, kMenuPageSize);
  FcitxCandidateWordSetChooseAndModifier(cand_list, DIGIT_STR_CHOOSE, FcitxKeyState_None);
  FcitxCandidateWordSetOverrideDefaultHighlight(cand_list, false);

  int active_index = 0;
  for (std::size_t i = 0; i < mod->menu_entries.size(); ++i) {
    const auto& entry = mod->menu_entries[i];
    const bool is_active = entry.scene_id == mod->active_scene;
    if (is_active) {
      active_index = static_cast<int>(i);
    }
    const std::string display = is_active ? ("* " + entry.label) : entry.label;
    FcitxCandidateWord word{};
    word.strWord = strdup(display.c_str());
    word.strExtra = nullptr;
    word.callback = OnMenuCandidateCommit;
    word.wordType = is_active ? MSG_FIRSTCAND : MSG_OTHER;
    word.extraType = MSG_OTHER;
    word.owner = mod;
    word.priv = strdup(entry.scene_id.c_str());
    FcitxCandidateWordAppend(cand_list, &word);
  }
  FcitxCandidateWordSetFocus(cand_list, active_index);

  FcitxMessages* aux_up = FcitxInputStateGetAuxUp(input);
  const char* title = _("Scene");
  FcitxMessagesAddMessageVStringAtLast(aux_up, MSG_TIPS, 1, &title);
  mod->menu_open = true;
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

boolean HandleMenuKey(VinputModule* mod, FcitxKeySym sym, unsigned int state,
                      INPUT_RETURN_VALUE* ret_val) {
  FcitxInputState* input = FcitxInstanceGetInputState(mod->instance);
  FcitxCandidateWordList* cand_list = FcitxInputStateGetCandidateList(input);
  *ret_val = IRV_DO_NOTHING;

  if (sym == FcitxKey_Escape || sym == FcitxKey_Shift_R) {
    CloseMenu(mod);
    return true;
  }
  if (sym == FcitxKey_Up || sym == FcitxKey_Down) {
    MoveMenuCursor(cand_list, sym == FcitxKey_Down);
    *ret_val = IRV_FLAG_UPDATE_INPUT_WINDOW;
    return true;
  }
  if (sym == FcitxKey_Page_Up || sym == FcitxKey_KP_Page_Up || sym == FcitxKey_Page_Down ||
      sym == FcitxKey_KP_Page_Down) {
    FlipMenuPage(cand_list, sym == FcitxKey_Page_Down || sym == FcitxKey_KP_Page_Down);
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
    mod->hotkey_held = false;
    mod->active_hotkey = ActiveHotkey::None;
    mod->command_mode = false;
    mod->owns_session = false;
  }
  if (!mod->menu_open && (mod->owns_session || !IsActiveStatus(status))) {
    UpdatePreedit(mod->instance, StatusPreeditText(status, mod->command_mode));
  }
}

void HandleRecognitionPartial(VinputModule* mod, const std::string& text) {
  if (!mod || mod->menu_open || !mod->owns_session || !IsActiveStatus(mod->status) ||
      text.empty()) {
    return;
  }
  UpdatePreedit(mod->instance, text);
}

void HandleRecognitionResult(VinputModule* mod, const std::string& payload) {
  if (!mod) {
    return;
  }
  const bool should_commit = mod->expecting_result;
  mod->hotkey_held = false;
  mod->active_hotkey = ActiveHotkey::None;
  mod->command_mode = false;
  mod->expecting_result = false;
  mod->owns_session = false;
  mod->status = Status::Idle;
  if (!should_commit) {
    return;
  }
  const auto parsed = vinput::result::Parse(payload);
  CommitText(mod->instance, parsed.commitText);
}

void HandleDaemonError(VinputModule* mod, const std::string& message) {
  if (!mod) {
    return;
  }
  mod->hotkey_held = false;
  mod->active_hotkey = ActiveHotkey::None;
  mod->command_mode = false;
  mod->expecting_result = false;
  mod->owns_session = false;
  mod->pending_cancel_idle = 0;
  mod->status = Status::Error;
  if (!mod->menu_open) {
    UpdatePreedit(mod->instance,
                  message.empty() ? _("Voice input daemon is unavailable.") : message);
  }
}

void CancelActiveSession(VinputModule* mod, bool commit_raw_text, bool force_cancel_daemon) {
  if (!mod) {
    return;
  }
  mod->shift_r_pending = false;
  CloseMenu(mod);
  const bool owns_active = mod->owns_session || mod->hotkey_held;
  if (!commit_raw_text) {
    mod->expecting_result = false;
    UpdatePreedit(mod->instance, {});
  }
  if ((owns_active || force_cancel_daemon) && (IsActiveStatus(mod->status) || mod->hotkey_held)) {
    mod->hotkey_held = false;
    mod->active_hotkey = ActiveHotkey::None;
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

void StopCurrentRecording(VinputModule* mod) {
  if (!mod || !mod->dbus_client) {
    return;
  }
  mod->status = Status::Stopping;
  UpdatePreedit(mod->instance, StatusPreeditText(Status::Stopping, mod->command_mode));
  mod->dbus_client->StopRecording(mod->active_scene);
}

boolean HandleVoiceKeyPress(VinputModule* mod, ActiveHotkey hotkey, INPUT_RETURN_VALUE* ret_val) {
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
    mod->command_mode = (hotkey == ActiveHotkey::Command);
    mod->expecting_result = true;
    mod->owns_session = true;
    mod->press_time = SteadyClock::now();
    mod->status = Status::Starting;
    mod->active_scene = LoadCoreConfig().scenes.activeScene;
    UpdatePreedit(mod->instance, StatusPreeditText(Status::Starting, mod->command_mode));
    if (mod->command_mode) {
      mod->dbus_client->StartCommandRecording(ExtractSelectedText(mod->instance));
    } else {
      mod->dbus_client->StartRecording();
    }
  }
  *ret_val = IRV_DO_NOTHING;
  return true;
}

boolean HandleVoiceKeyRelease(VinputModule* mod, ActiveHotkey hotkey, INPUT_RETURN_VALUE* ret_val) {
  if (!mod || !mod->hotkey_held || mod->active_hotkey != hotkey) {
    return false;
  }
  mod->hotkey_held = false;
  const auto held = SteadyClock::now() - mod->press_time;
  if (held >= kHoldThreshold &&
      (mod->status == Status::Starting || mod->status == Status::Recording)) {
    StopCurrentRecording(mod);
  }
  *ret_val = IRV_DO_NOTHING;
  return true;
}

boolean OnPreInputFilter(void* arg, FcitxKeySym sym, unsigned int state,
                         INPUT_RETURN_VALUE* ret_val) {
  auto* mod = static_cast<VinputModule*>(arg);
  if (!mod) {
    return false;
  }
  if (mod->menu_open) {
    return HandleMenuKey(mod, sym, state, ret_val);
  }
  if (sym == FcitxKey_Shift_R) {
    mod->shift_r_pending = !IsActiveStatus(mod->status);
    return false;
  }
  mod->shift_r_pending = false;

  if (sym == FcitxKey_Alt_R) {
    return HandleVoiceKeyPress(mod, ActiveHotkey::Trigger, ret_val);
  }
  if (sym == FcitxKey_Control_R) {
    return HandleVoiceKeyPress(mod, ActiveHotkey::Command, ret_val);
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

boolean OnPreReleaseInputFilter(void* arg, FcitxKeySym sym, unsigned int /*state*/,
                                INPUT_RETURN_VALUE* ret_val) {
  auto* mod = static_cast<VinputModule*>(arg);
  if (!mod) {
    return false;
  }
  if (mod->menu_open) {
    *ret_val = IRV_DO_NOTHING;
    return true;
  }
  if (sym == FcitxKey_Shift_R) {
    if (mod->shift_r_pending && !IsActiveStatus(mod->status)) {
      mod->shift_r_pending = false;
      OpenSceneMenu(mod);
      *ret_val = IRV_DO_NOTHING;
      return true;
    }
    mod->shift_r_pending = false;
    return false;
  }
  if (sym == FcitxKey_Alt_R) {
    return HandleVoiceKeyRelease(mod, ActiveHotkey::Trigger, ret_val);
  }
  if (sym == FcitxKey_Control_R) {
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

void* VinputCreate(FcitxInstance* instance) {
  vinput::i18n::Init();
  auto* mod = new VinputModule();
  mod->instance = instance;
  mod->active_scene = LoadCoreConfig().scenes.activeScene;

  vinput::fcitx4::DaemonCallbacks callbacks;
  callbacks.on_status_changed = [mod](Status status) { HandleStatusChanged(mod, status); };
  callbacks.on_recognition_partial = [mod](const std::string& text) {
    HandleRecognitionPartial(mod, text);
  };
  callbacks.on_recognition_result = [mod](const std::string& payload) {
    HandleRecognitionResult(mod, payload);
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
    VinputCreate, VinputSetFD, VinputProcessEvent, VinputDestroy, nullptr,
};
}
