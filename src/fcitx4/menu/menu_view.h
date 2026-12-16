#pragma once

#include <fcitx/fcitx.h>
#include <fcitx/ime.h>
#include <fcitx/keys.h>
#include <vector>

#include "common/asr/recognition_result.h"
#include "common/dbus/dbus_interface.h"

namespace vinput::fcitx4 {

struct VinputModule;

void OpenPaletteMenu(VinputModule* mod);
void RebuildPaletteMenu(VinputModule* mod, bool preserve_focus = false);
void HandleClientStatuses(VinputModule* mod,
                          const std::vector<vinput::dbus::ClientStatus>& statuses);
void OpenResultMenu(VinputModule* mod, const vinput::result::Payload& payload);
void CloseMenu(VinputModule* mod);
boolean HandleMenuKey(VinputModule* mod, FcitxKeySym sym, unsigned int state,
                      INPUT_RETURN_VALUE* ret_val);

} // namespace vinput::fcitx4
