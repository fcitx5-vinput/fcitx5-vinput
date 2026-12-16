#pragma once

#include <string>

#include "common/config/core_config_types.h"

namespace vinput::frontend {

[[nodiscard]] std::string ResolveLocalAsrProviderId(const CoreConfig& config);
void PopLastUtf8Char(std::string* text);

} // namespace vinput::frontend
