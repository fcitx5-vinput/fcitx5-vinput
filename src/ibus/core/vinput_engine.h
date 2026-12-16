#pragma once

#include <ibus.h>

G_BEGIN_DECLS

#define IBUS_TYPE_VINPUT_ENGINE (ibus_vinput_engine_get_type())
#define IBUS_VINPUT_ENGINE(obj)                                                                    \
  (G_TYPE_CHECK_INSTANCE_CAST((obj), IBUS_TYPE_VINPUT_ENGINE, IBusVinputEngine))

typedef struct _IBusVinputEngine IBusVinputEngine;
typedef struct _IBusVinputEngineClass IBusVinputEngineClass;

GType ibus_vinput_engine_get_type(void);

G_END_DECLS
