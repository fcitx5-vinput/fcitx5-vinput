#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "fcitx4/dbus_client.h"

namespace vinput::fcitx4 {

enum class PaletteKind : std::uint8_t {
  CommandEntry,
  Asr,
  Scene,
  CommandModel,
  Process,
};

struct PaletteItem {
  PaletteKind kind = PaletteKind::Scene;
  std::string id;
  std::string title;
  std::string text;
  std::string extra;
  std::string search_text;
  std::string provider_id;
  std::string model_id;
  std::string command_token;
  bool active = false;
};

struct PaletteActionResult {
  bool close_menu = true;
  bool is_error = false;
  std::string next_query;
  std::string message;
  std::string updated_scene;
};

class PaletteState {
public:
  void Reload(DbusClient* dbus_client);
  std::vector<const PaletteItem*> FilteredItems(std::string_view raw_query) const;
  std::string MenuTitle(std::string_view raw_query) const;
  PaletteActionResult Execute(const PaletteItem& item, DbusClient* dbus_client) const;

private:
  std::vector<PaletteItem> items_;
};

void PopLastUtf8Char(std::string* text);
void AppendCodepointUtf8(std::uint32_t cp, std::string* out);
std::string FoldStreamingText(const std::string& text, int max_width);

} // namespace vinput::fcitx4
