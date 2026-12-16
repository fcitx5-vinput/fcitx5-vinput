#pragma once

#include <ibus.h>
#include <vector>

#include "common/asr/recognition_result.h"
#include "common/dbus/dbus_interface.h"

#include "ibus/core/engine_state.h"

namespace vinput::ibus {

void CloseMenu(IBusEngine* engine, EngineState* state);
void OpenPaletteMenu(IBusEngine* engine, EngineState* state);
void OpenResultMenu(IBusEngine* engine, EngineState* state, const vinput::result::Payload& payload);
void HandleClientStatuses(IBusEngine* engine, EngineState* state,
                          const std::vector<vinput::dbus::ClientStatus>& statuses);
gboolean HandleMenuKeyEvent(IBusEngine* engine, EngineState* state, guint keyval, guint modifiers,
                            gboolean is_release);

} // namespace vinput::ibus
