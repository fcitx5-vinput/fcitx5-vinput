#include "ibus/vinput_engine.h"

#include <memory>
#include <string>

#include "common/asr/recognition_result.h"
#include "common/dbus/dbus_interface.h"

#include "ibus/dbus_client.h"

namespace {

using vinput::dbus::Status;

bool IsVoiceHotkey(guint keyval) {
  return keyval == IBUS_KEY_Alt_R || keyval == IBUS_KEY_F9;
}

bool IsActiveStatus(Status status) {
  return status != Status::Idle && status != Status::Error;
}

const char* StatusPreeditText(Status status) {
  switch (status) {
  case Status::Starting:
    return "... Starting ...";
  case Status::Recording:
    return "... Recording ...";
  case Status::Stopping:
  case Status::Inferring:
    return "... Recognizing ...";
  case Status::Postprocessing:
    return "... Postprocessing ... (Esc: Cancel)";
  case Status::Idle:
  case Status::Error:
    return "";
  }
  return "";
}

struct EngineState {
  std::unique_ptr<vinput::ibus::DbusClient> dbus_client;
  Status status = Status::Idle;
  bool focused = false;
  bool hotkey_held = false;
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

G_DEFINE_TYPE(IBusVinputEngine, ibus_vinput_engine, IBUS_TYPE_ENGINE)

namespace {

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
  }
  UpdatePreedit(IBUS_ENGINE(self), StatusPreeditText(status));
}

void HandleRecognitionPartial(IBusVinputEngine* self, const std::string& text) {
  auto* state = self->state;
  if (!state || !state->focused || !IsActiveStatus(state->status)) {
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
  state->hotkey_held = false;
  state->status = Status::Idle;
  if (!state->focused) {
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
  state->status = Status::Error;
  if (state->focused) {
    UpdatePreedit(IBUS_ENGINE(self), message.empty() ? "Voice input daemon error." : message);
  }
}

void CancelActiveSession(IBusVinputEngine* self, bool user_initiated) {
  auto* state = self->state;
  if (!state) {
    return;
  }
  if (IsActiveStatus(state->status) || state->hotkey_held) {
    state->hotkey_held = false;
    state->status = Status::Idle;
    if (state->dbus_client) {
      state->dbus_client->CancelOperation(user_initiated);
    }
  }
  ibus_engine_hide_preedit_text(IBUS_ENGINE(self));
}

gboolean HandleHotkeyEvent(IBusVinputEngine* self, gboolean is_release) {
  auto* state = self->state;
  if (!state || !state->dbus_client) {
    return FALSE;
  }
  if (!is_release) {
    if (!state->hotkey_held && !IsActiveStatus(state->status)) {
      state->hotkey_held = true;
      state->status = Status::Starting;
      UpdatePreedit(IBUS_ENGINE(self), StatusPreeditText(Status::Starting));
      state->dbus_client->StartRecording();
    }
    return TRUE;
  }
  if (state->hotkey_held) {
    state->hotkey_held = false;
    if (state->status == Status::Starting || state->status == Status::Recording) {
      state->status = Status::Stopping;
      UpdatePreedit(IBUS_ENGINE(self), StatusPreeditText(Status::Stopping));
      state->dbus_client->StopRecording();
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
  if (IsVoiceHotkey(keyval)) {
    return HandleHotkeyEvent(self, is_release);
  }

  if (!is_release && keyval == IBUS_KEY_Escape &&
      (IsActiveStatus(state->status) || state->hotkey_held)) {
    CancelActiveSession(self, true);
    return TRUE;
  }

  return FALSE;
}

void OnFocusIn(IBusEngine* engine) {
  auto* self = IBUS_VINPUT_ENGINE(engine);
  if (self->state) {
    self->state->focused = true;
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
