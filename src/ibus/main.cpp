#include <cstring>
#include <ibus.h>

#include "common/i18n.h"

#include "ibus/vinput_engine.h"

namespace {

constexpr const char* kComponentName = "org.freedesktop.IBus.Vinput";
constexpr const char* kEngineName = "vinput";

void OnBusDisconnected(IBusBus* /*bus*/, gpointer /*user_data*/) {
  ibus_quit();
}

bool HasIbusFlag(int argc, char* argv[]) {
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--ibus") == 0) {
      return true;
    }
  }
  return false;
}

} // namespace

int main(int argc, char* argv[]) {
  vinput::i18n::Init();
  ibus_init();

  IBusBus* bus = ibus_bus_new();
  if (!bus || !ibus_bus_is_connected(bus)) {
    if (bus) {
      g_object_unref(bus);
    }
    return 1;
  }

  g_signal_connect(bus, "disconnected", G_CALLBACK(OnBusDisconnected), nullptr);

  IBusFactory* factory = ibus_factory_new(ibus_bus_get_connection(bus));
  ibus_factory_add_engine(factory, kEngineName, IBUS_TYPE_VINPUT_ENGINE);

  if (HasIbusFlag(argc, argv)) {
    ibus_bus_request_name(bus, kComponentName, 0);
  } else {
    IBusComponent* component =
        ibus_component_new(kComponentName, "Vinput Voice Input Engine", "0.0.0", "GPL-3.0-or-later",
                           "Vinput Contributors", "https://github.com/fcitx5-vinput/fcitx5-vinput",
                           "", "fcitx5-vinput");
    ibus_component_add_engine(component,
                              ibus_engine_desc_new(kEngineName, "Vinput Voice Input",
                                                   "Voice input frontend for vinput-daemon", "zh",
                                                   "GPL-3.0-or-later", "Vinput Contributors",
                                                   "audio-input-microphone", "default"));
    ibus_bus_register_component(bus, component);
    g_object_unref(component);
  }

  ibus_main();

  g_object_unref(factory);
  g_object_unref(bus);
  return 0;
}
