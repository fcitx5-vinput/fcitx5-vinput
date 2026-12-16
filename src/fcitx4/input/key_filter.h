#pragma once

#include <fcitx/fcitx.h>
#include <fcitx/ime.h>
#include <fcitx/keys.h>

namespace vinput::fcitx4 {

boolean OnPreInputFilter(void* arg, FcitxKeySym sym, unsigned int state,
                         INPUT_RETURN_VALUE* ret_val);
boolean OnPreReleaseInputFilter(void* arg, FcitxKeySym sym, unsigned int state,
                                INPUT_RETURN_VALUE* ret_val);

} // namespace vinput::fcitx4
