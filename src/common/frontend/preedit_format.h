#pragma once

#include <string>
#include <string_view>

#include "common/dbus/dbus_interface.h"

namespace vinput::frontend {

[[nodiscard]] const char* StatusPreeditText(vinput::dbus::Status status, bool command_mode);

[[nodiscard]] std::string LimitPreviewText(std::string_view text, int max_display_width);

[[nodiscard]] std::string ComposeLivePreedit(const std::string& transcript_text,
                                             const std::string& fallback_text,
                                             int max_display_width = 0);

} // namespace vinput::frontend
