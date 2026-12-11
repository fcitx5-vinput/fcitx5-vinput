#pragma once

#include <ibus.h>

G_BEGIN_DECLS

#define IBUS_TYPE_VINPUT_ENGINE (ibus_vinput_engine_get_type())
G_DECLARE_FINAL_TYPE(IBusVinputEngine, ibus_vinput_engine, IBUS, VINPUT_ENGINE, IBusEngine)

G_END_DECLS
