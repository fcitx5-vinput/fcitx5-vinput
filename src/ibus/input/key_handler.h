#pragma once

#include <glib.h>
#include <ibus.h>

#include "ibus/core/engine_state.h"

namespace vinput::ibus {

gboolean ProcessEngineKeyEvent(IBusEngine* engine, EngineState* state, guint keyval,
                               guint modifiers);

} // namespace vinput::ibus
