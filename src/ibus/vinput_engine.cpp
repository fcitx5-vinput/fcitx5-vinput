#include "ibus/vinput_engine.h"

#include <algorithm>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "common/asr/recognition_result.h"
#include "common/config/core_config.h"
#include "common/dbus/dbus_interface.h"
#include "common/i18n.h"
#include "common/scene/postprocess_scene.h"

#include "ibus/dbus_client.h"

namespace {

using SteadyClock = std::chrono::steady_clock;
using vinput::dbus::Status;

constexpr auto kHoldThreshold = std::chrono::milliseconds(200);
constexpr guint kMenuPageSize = 9;

enum class ActiveHotkey : std::uint8_t { None, Trigger, Command };

struct MenuEntry {
  std::string scene_id;
  std::string label;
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

std::string ExtractSelectedText(IBusEngine* engine) {
  IBusText* text = nullptr;
  guint cursor_pos = 0;
  guint anchor_pos = 0;
  ibus_engine_get_surrounding_text(engine, &text, &cursor_pos, &anchor_pos);
  if (!text || cursor_pos == anchor_pos) {
    return {};
  }
  const gchar* raw = ibus_text_get_text(text);
  if (!raw) {
    return {};
  }
  const guint start_char = std::min(cursor_pos, anchor_pos);
  const guint end_char = std::max(cursor_pos, anchor_pos);
  const gchar* start_ptr = g_utf8_offset_to_pointer(raw, start_char);
  const gchar* end_ptr = g_utf8_offset_to_pointer(raw, end_char);
  if (!start_ptr || !end_ptr || end_ptr <= start_ptr) {
    return {};
  }
  return std::string(start_ptr, static_cast<std::size_t>(end_ptr - start_ptr));
}

struct EngineState {
  std::unique_ptr<vinput::ibus::DbusClient> dbus_client;
  IBusLookupTable* lookup_table = nullptr;
  std::vector<MenuEntry> menu_entries;
  std::string active_scene;
  Status status = Status::Idle;
  ActiveHotkey active_hotkey = ActiveHotkey::None;
  SteadyClock::time_point press_time{};
  bool focused = false;
  bool hotkey_held = false;
  bool command_mode = false;
  bool menu_open = false;
  bool expecting_result = false;
  bool shift_r_pending = false;

  ~EngineState() {
    if (lookup_table) {
      g_object_unref(lookup_table);
      lookup_table = nullptr;
    }
  }
};

void UpdatePreedit(IBusEngine* engine, const std::string& text) {
  if (text.empty()) {
    ibus_engine_hide_preedit_text(engine);
    return;
  }
  IBusText* ibus_text = ibus_text_new_from_string(text.c_str());
  const guint len = static_cast<guint>(g_utf8_strlen(text.c_str(), -1));
  ibus_engine_update_preedit_text(engine, ibus_text, len, TRUE);
}

void CommitText(IBusEngine* engine, const std::string& text) {
  ibus_engine_hide_preedit_text(engine);
  if (text.empty()) {
    return;
  }
  IBusText* ibus_text = ibus_text_new_from_string(text.c_str());
  ibus_engine_commit_text(engine, ibus_text);
}

} // namespace

struct _IBusVinputEngine {
  IBusEngine parent;
  EngineState* state;
};

struct _IBusVinputEngineClass {
  IBusEngineClass parent_class;
};

G_DEFINE_TYPE(IBusVinputEngine, ibus_vinput_engine, IBUS_TYPE_ENGINE)

namespace {

void CloseMenu(IBusVinputEngine* self) {
  auto* state = self->state;
  if (!state || !state->menu_open) {
    return;
  }
  state->menu_open = false;
  state->menu_entries.clear();
  ibus_engine_hide_lookup_table(IBUS_ENGINE(self));
  ibus_engine_hide_preedit_text(IBUS_ENGINE(self));
}

void RefreshMenuDisplay(IBusVinputEngine* self) {
  auto* state = self->state;
  if (!state || !state->lookup_table) {
    return;
  }
  UpdatePreedit(IBUS_ENGINE(self), _("Scene"));
  ibus_engine_update_lookup_table(IBUS_ENGINE(self), state->lookup_table, TRUE);
}

void OpenSceneMenu(IBusVinputEngine* self) {
  auto* state = self->state;
  if (!state) {
    return;
  }
  CoreConfig config = LoadCoreConfig();
  state->active_scene = config.scenes.activeScene;
  state->menu_entries.clear();
  for (const auto& def : config.scenes.definitions) {
    const std::string label = def.label.empty() ? def.id : def.label;
    state->menu_entries.push_back({def.id, label});
  }
  if (state->menu_entries.empty()) {
    state->menu_entries.push_back({std::string(vinput::scene::kRawSceneId), _("Raw")});
  }

  if (!state->lookup_table) {
    state->lookup_table = ibus_lookup_table_new(kMenuPageSize, 0, TRUE, TRUE);
    g_object_ref_sink(state->lookup_table);
  }
  ibus_lookup_table_clear(state->lookup_table);

  guint active_index = 0;
  for (std::size_t i = 0; i < state->menu_entries.size(); ++i) {
    const auto& entry = state->menu_entries[i];
    const bool is_active = entry.scene_id == state->active_scene;
    if (is_active) {
      active_index = static_cast<guint>(i);
    }
    const std::string display = is_active ? ("* " + entry.label) : entry.label;
    ibus_lookup_table_append_candidate(state->lookup_table,
                                       ibus_text_new_from_string(display.c_str()));
  }
  ibus_lookup_table_set_cursor_pos(state->lookup_table, active_index);
  state->menu_open = true;
  RefreshMenuDisplay(self);
}

void SelectMenuIndex(IBusVinputEngine* self, guint index) {
  auto* state = self->state;
  if (!state || index >= state->menu_entries.size()) {
    return;
  }
  CoreConfig config = LoadCoreConfig();
  config.scenes.activeScene = state->menu_entries[index].scene_id;
  if (!SaveCoreConfig(config)) {
    UpdatePreedit(IBUS_ENGINE(self), _("Failed to save config."));
    return;
  }
  state->active_scene = config.scenes.activeScene;
  CloseMenu(self);
}

gboolean HandleMenuKeyEvent(IBusVinputEngine* self, guint keyval, gboolean is_release) {
  auto* state = self->state;
  if (!state || !state->menu_open || is_release) {
    return state && state->menu_open ? TRUE : FALSE;
  }
  if (keyval == IBUS_KEY_Escape || keyval == IBUS_KEY_Shift_R) {
    CloseMenu(self);
    return TRUE;
  }
  if (keyval == IBUS_KEY_Up) {
    ibus_lookup_table_cursor_up(state->lookup_table);
    RefreshMenuDisplay(self);
    return TRUE;
  }
  if (keyval == IBUS_KEY_Down) {
    ibus_lookup_table_cursor_down(state->lookup_table);
    RefreshMenuDisplay(self);
    return TRUE;
  }
  if (keyval == IBUS_KEY_Page_Up || keyval == IBUS_KEY_KP_Page_Up) {
    ibus_lookup_table_page_up(state->lookup_table);
    RefreshMenuDisplay(self);
    return TRUE;
  }
  if (keyval == IBUS_KEY_Page_Down || keyval == IBUS_KEY_KP_Page_Down) {
    ibus_lookup_table_page_down(state->lookup_table);
    RefreshMenuDisplay(self);
    return TRUE;
  }
  if (keyval == IBUS_KEY_Return || keyval == IBUS_KEY_KP_Enter) {
    SelectMenuIndex(self, ibus_lookup_table_get_cursor_pos(state->lookup_table));
    return TRUE;
  }
  if (keyval >= IBUS_KEY_1 && keyval <= IBUS_KEY_9) {
    const guint page_size = ibus_lookup_table_get_page_size(state->lookup_table);
    const guint cursor = ibus_lookup_table_get_cursor_pos(state->lookup_table);
    const guint page_start = (cursor / page_size) * page_size;
    SelectMenuIndex(self, page_start + (keyval - IBUS_KEY_1));
    return TRUE;
  }
  return TRUE;
}

void HandleStatusChanged(IBusVinputEngine* self, Status status) {
  auto* state = self->state;
  if (!state) {
    return;
  }
  state->status = status;
  if (!state->focused) {
    return;
  }
  if (!IsActiveStatus(status)) {
    state->hotkey_held = false;
    state->active_hotkey = ActiveHotkey::None;
    state->command_mode = false;
  }
  if (!state->menu_open) {
    UpdatePreedit(IBUS_ENGINE(self), StatusPreeditText(status, state->command_mode));
  }
}

void HandleRecognitionPartial(IBusVinputEngine* self, const std::string& text) {
  auto* state = self->state;
  if (!state || !state->focused || state->menu_open || !IsActiveStatus(state->status)) {
    return;
  }
  if (!text.empty()) {
    UpdatePreedit(IBUS_ENGINE(self), text);
  }
}

void HandleRecognitionResult(IBusVinputEngine* self, const std::string& payload) {
  auto* state = self->state;
  if (!state) {
    return;
  }
  const bool should_commit = state->focused && state->expecting_result;
  state->hotkey_held = false;
  state->active_hotkey = ActiveHotkey::None;
  state->command_mode = false;
  state->expecting_result = false;
  state->status = Status::Idle;
  if (!should_commit) {
    return;
  }
  const auto parsed = vinput::result::Parse(payload);
  CommitText(IBUS_ENGINE(self), parsed.commitText);
}

void HandleDaemonError(IBusVinputEngine* self, const std::string& message) {
  auto* state = self->state;
  if (!state) {
    return;
  }
  state->hotkey_held = false;
  state->active_hotkey = ActiveHotkey::None;
  state->command_mode = false;
  state->expecting_result = false;
  state->status = Status::Error;
  if (state->focused && !state->menu_open) {
    UpdatePreedit(IBUS_ENGINE(self),
                  message.empty() ? _("Voice input daemon is unavailable.") : message);
  }
}

void CancelActiveSession(IBusVinputEngine* self, bool commit_raw_text) {
  auto* state = self->state;
  if (!state) {
    return;
  }
  state->shift_r_pending = false;
  CloseMenu(self);
  if (!commit_raw_text) {
    state->expecting_result = false;
  }
  if (IsActiveStatus(state->status) || state->hotkey_held) {
    state->hotkey_held = false;
    state->active_hotkey = ActiveHotkey::None;
    state->command_mode = false;
    state->expecting_result = commit_raw_text;
    state->status = Status::Idle;
    if (state->dbus_client) {
      state->dbus_client->CancelOperation(commit_raw_text);
    }
  }
  if (!commit_raw_text) {
    ibus_engine_hide_preedit_text(IBUS_ENGINE(self));
  }
}

void StopCurrentRecording(IBusVinputEngine* self) {
  auto* state = self->state;
  if (!state || !state->dbus_client) {
    return;
  }
  state->status = Status::Stopping;
  UpdatePreedit(IBUS_ENGINE(self), StatusPreeditText(Status::Stopping, state->command_mode));
  state->dbus_client->StopRecording(state->active_scene);
}

gboolean HandleVoiceHotkey(IBusVinputEngine* self, ActiveHotkey hotkey, gboolean is_release) {
  auto* state = self->state;
  if (!state || !state->dbus_client) {
    return FALSE;
  }
  if (!is_release) {
    if (state->hotkey_held) {
      return TRUE;
    }
    if (state->status == Status::Starting || state->status == Status::Recording) {
      if (state->active_hotkey == hotkey) {
        StopCurrentRecording(self);
      }
      return TRUE;
    }
    if (!IsActiveStatus(state->status)) {
      state->hotkey_held = true;
      state->active_hotkey = hotkey;
      state->command_mode = (hotkey == ActiveHotkey::Command);
      state->expecting_result = true;
      state->press_time = SteadyClock::now();
      state->status = Status::Starting;
      UpdatePreedit(IBUS_ENGINE(self), StatusPreeditText(Status::Starting, state->command_mode));
      if (state->command_mode) {
        state->dbus_client->StartCommandRecording(ExtractSelectedText(IBUS_ENGINE(self)));
      } else {
        state->dbus_client->StartRecording();
      }
    }
    return TRUE;
  }

  if (state->hotkey_held && state->active_hotkey == hotkey) {
    state->hotkey_held = false;
    const auto held = SteadyClock::now() - state->press_time;
    if (held >= kHoldThreshold &&
        (state->status == Status::Starting || state->status == Status::Recording)) {
      StopCurrentRecording(self);
    }
    return TRUE;
  }
  return FALSE;
}

gboolean OnProcessKeyEvent(IBusEngine* engine, guint keyval, guint /*keycode*/, guint modifiers) {
  auto* self = IBUS_VINPUT_ENGINE(engine);
  auto* state = self->state;
  if (!state) {
    return FALSE;
  }

  const gboolean is_release = (modifiers & IBUS_RELEASE_MASK) != 0;
  if (state->menu_open) {
    return HandleMenuKeyEvent(self, keyval, is_release);
  }
  if (keyval == IBUS_KEY_Shift_R) {
    if (!is_release) {
      state->shift_r_pending = !IsActiveStatus(state->status);
      return FALSE;
    }
    if (state->shift_r_pending && !IsActiveStatus(state->status)) {
      state->shift_r_pending = false;
      OpenSceneMenu(self);
      return TRUE;
    }
    state->shift_r_pending = false;
    return FALSE;
  }
  state->shift_r_pending = false;

  if (keyval == IBUS_KEY_Alt_R) {
    return HandleVoiceHotkey(self, ActiveHotkey::Trigger, is_release);
  }
  if (keyval == IBUS_KEY_Control_R) {
    return HandleVoiceHotkey(self, ActiveHotkey::Command, is_release);
  }
  if (!is_release && keyval == IBUS_KEY_Escape &&
      (IsActiveStatus(state->status) || state->hotkey_held)) {
    CancelActiveSession(self, false);
    return TRUE;
  }
  if (!is_release && state->hotkey_held) {
    CancelActiveSession(self, false);
    return FALSE;
  }
  if (!is_release && (keyval == IBUS_KEY_Return || keyval == IBUS_KEY_KP_Enter) &&
      !state->command_mode && state->status == Status::Postprocessing) {
    CancelActiveSession(self, true);
    return TRUE;
  }
  return FALSE;
}

void OnEnable(IBusEngine* engine) {
  IBusText* text = nullptr;
  guint cursor_pos = 0;
  guint anchor_pos = 0;
  ibus_engine_get_surrounding_text(engine, &text, &cursor_pos, &anchor_pos);
  IBUS_ENGINE_CLASS(ibus_vinput_engine_parent_class)->enable(engine);
}

void OnFocusIn(IBusEngine* engine) {
  auto* self = IBUS_VINPUT_ENGINE(engine);
  if (self->state) {
    self->state->focused = true;
    self->state->active_scene = LoadCoreConfig().scenes.activeScene;
    if (self->state->dbus_client) {
      self->state->dbus_client->QueryStatus();
    }
  }
  IBUS_ENGINE_CLASS(ibus_vinput_engine_parent_class)->focus_in(engine);
}

void OnFocusOut(IBusEngine* engine) {
  auto* self = IBUS_VINPUT_ENGINE(engine);
  if (self->state) {
    self->state->focused = false;
    CancelActiveSession(self, false);
  }
  IBUS_ENGINE_CLASS(ibus_vinput_engine_parent_class)->focus_out(engine);
}

void OnReset(IBusEngine* engine) {
  auto* self = IBUS_VINPUT_ENGINE(engine);
  CancelActiveSession(self, false);
  IBUS_ENGINE_CLASS(ibus_vinput_engine_parent_class)->reset(engine);
}

void OnDisable(IBusEngine* engine) {
  auto* self = IBUS_VINPUT_ENGINE(engine);
  if (self->state) {
    self->state->focused = false;
    CancelActiveSession(self, false);
  }
  IBUS_ENGINE_CLASS(ibus_vinput_engine_parent_class)->disable(engine);
}

void OnDestroy(IBusObject* object) {
  auto* self = IBUS_VINPUT_ENGINE(object);
  if (self->state) {
    delete self->state;
    self->state = nullptr;
  }
  IBUS_OBJECT_CLASS(ibus_vinput_engine_parent_class)->destroy(object);
}

} // namespace

static void ibus_vinput_engine_class_init(IBusVinputEngineClass* klass) {
  IBusObjectClass* ibus_object_class = IBUS_OBJECT_CLASS(klass);
  ibus_object_class->destroy = OnDestroy;

  IBusEngineClass* engine_class = IBUS_ENGINE_CLASS(klass);
  engine_class->process_key_event = OnProcessKeyEvent;
  engine_class->enable = OnEnable;
  engine_class->focus_in = OnFocusIn;
  engine_class->focus_out = OnFocusOut;
  engine_class->reset = OnReset;
  engine_class->disable = OnDisable;
}

static void ibus_vinput_engine_init(IBusVinputEngine* self) {
  self->state = new EngineState();

  vinput::ibus::DaemonCallbacks callbacks;
  callbacks.on_status_changed = [self](Status status) { HandleStatusChanged(self, status); };
  callbacks.on_recognition_partial = [self](const std::string& text) {
    HandleRecognitionPartial(self, text);
  };
  callbacks.on_recognition_result = [self](const std::string& payload) {
    HandleRecognitionResult(self, payload);
  };
  callbacks.on_error = [self](const std::string& message) { HandleDaemonError(self, message); };

  self->state->dbus_client = std::make_unique<vinput::ibus::DbusClient>(std::move(callbacks));
  self->state->dbus_client->Connect();
}
