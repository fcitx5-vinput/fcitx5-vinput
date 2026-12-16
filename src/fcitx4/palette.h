#pragma once

#include <cstddef>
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
  void Reload(const std::vector<vinput::dbus::ClientStatus>* cached_statuses = nullptr);
  void SetQuery(std::string query);
  void Clear();
  const std::string& Query() const noexcept { return query_; }
  std::size_t VisibleCount() const noexcept { return filtered_indices_.size(); }
  const PaletteItem* VisibleItem(std::size_t visible_index) const noexcept;
  int ActiveVisibleIndex() const noexcept;
  std::string MenuTitle() const;
  PaletteActionResult ExecuteVisible(std::size_t visible_index, DbusClient* dbus_client) const;

private:
  void RefreshFilter();

  std::vector<PaletteItem> items_;
  std::vector<std::size_t> filtered_indices_;
  std::string query_;
};

void PopLastUtf8Char(std::string* text);
void AppendCodepointUtf8(std::uint32_t cp, std::string* out);
std::string FoldStreamingText(const std::string& text, int max_width);

} // namespace vinput::fcitx4
