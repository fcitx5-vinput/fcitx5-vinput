#include "common/frontend/palette_core.h"

#include <cstddef>
#include <string>
#include <variant>

#include "common/config/core_config_types.h"

namespace vinput::frontend {

std::string ResolveLocalAsrProviderId(const CoreConfig& config) {
  for (const auto& prov : config.asr.providers) {
    if (const auto* local = std::get_if<LocalAsrProvider>(&prov)) {
      if (!local->id.empty()) {
        return local->id;
      }
    }
  }
  return "sherpa-onnx";
}

void PopLastUtf8Char(std::string* text) {
  if (text == nullptr || text->empty()) {
    return;
  }
  std::size_t pos = text->size();
  while (pos > 0) {
    --pos;
    if ((static_cast<unsigned char>((*text)[pos]) & 0xC0U) != 0x80U) {
      break;
    }
  }
  text->erase(pos);
}

} // namespace vinput::frontend
