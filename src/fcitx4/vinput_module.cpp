#include <fcitx/fcitx.h>
#include <fcitx/instance.h>
#include <fcitx/module.h>

namespace {

void* VinputCreate(FcitxInstance* instance) {
  (void)instance;
  return nullptr;
}

void VinputDestroy(void* arg) {
  (void)arg;
}

} // namespace

extern "C" {
FCITX_DEFINE_PLUGIN(fcitx_vinput, module, FcitxModule) = {
    VinputCreate, nullptr, nullptr, VinputDestroy, nullptr,
};
}
