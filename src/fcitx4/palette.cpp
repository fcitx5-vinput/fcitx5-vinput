#include "fcitx4/palette.h"

#include <algorithm>
#include <cctype>
#include <fmt/printf.h>
#include <optional>
#include <sstream>
#include <unordered_map>
#include <utility>
#include <variant>

#include "config.h"
#if VINPUT_ENABLE_LOCAL_ASR
#include "common/asr/model_manager.h"
#endif
#include "common/client/client_manager.h"
#include "common/config/core_config.h"
#include "common/config/core_config_types.h"
#include "common/config/core_config_view.h"
#include "common/i18n.h"
#include "common/llm/provider_model_cache.h"
#include "common/registry/registry_i18n.h"
#include "common/scene/postprocess_scene.h"

namespace vinput::fcitx4 {

namespace {

struct CommandDef {
  const char* name;
  const char* alias;
  PaletteKind target;
  const char* title_msgid;
  const char* desc_msgid;
};

constexpr CommandDef kCommands[] = {
    {"model", "m", PaletteKind::CommandModel, "Cmd-Model", "Switch command model"},
    {"asr", "a", PaletteKind::Asr, "ASR", "Switch ASR provider or model"},
    {"scene", "s", PaletteKind::Scene, "Scene", "Switch dictation scene"},
    {"proc", "p", PaletteKind::Process, "Process", "Manage client processes"},
};

struct ParsedQuery {
  const CommandDef* command = nullptr;
  std::string terms;
  bool slash_mode = false;
};

std::string ToLowerAscii(std::string text) {
  std::ranges::transform(text, text.begin(),
                         [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return text;
}

bool MatchesTerms(const std::string& haystack, const std::string& terms) {
  if (terms.empty()) {
    return true;
  }
  const std::string lower_hay = ToLowerAscii(haystack);
  std::istringstream iss(ToLowerAscii(terms));
  std::string tok;
  while (iss >> tok) {
    if (lower_hay.find(tok) == std::string::npos) {
      return false;
    }
  }
  return true;
}

const CommandDef* FindCommand(std::string_view token) {
  const std::string lower = ToLowerAscii(std::string(token));
  for (const auto& cmd : kCommands) {
    if (lower == cmd.name || lower == cmd.alias) {
      return &cmd;
    }
  }
  return nullptr;
}

ParsedQuery ParseQuery(std::string_view raw) {
  ParsedQuery out;
  while (!raw.empty() && std::isspace(static_cast<unsigned char>(raw.front())) != 0) {
    raw.remove_prefix(1);
  }
  if (raw.empty()) {
    return out;
  }
  if (raw.front() == '/') {
    out.slash_mode = true;
    raw.remove_prefix(1);
    std::size_t end = 0;
    while (end < raw.size() && std::isspace(static_cast<unsigned char>(raw[end])) == 0 &&
           raw[end] != '/') {
      ++end;
    }
    if (end > 0) {
      out.command = FindCommand(raw.substr(0, end));
    }
    raw.remove_prefix(end);
  }
  while (!raw.empty() &&
         (std::isspace(static_cast<unsigned char>(raw.front())) != 0 || raw.front() == '/')) {
    raw.remove_prefix(1);
  }
  out.terms = std::string(raw);
  return out;
}

void AppendCommandEntries(std::vector<PaletteItem>* items) {
  for (const auto& cmd : kCommands) {
    const std::string text = fmt::sprintf("/%s (/%s)", cmd.name, cmd.alias);
    const std::string desc = _(cmd.desc_msgid);
    items->push_back(PaletteItem{
        .kind = PaletteKind::CommandEntry,
        .id = cmd.name,
        .title = _(cmd.title_msgid),
        .text = text,
        .extra = desc,
        .search_text = std::string(cmd.name) + " " + cmd.alias + " " + desc,
        .provider_id = {},
        .model_id = {},
        .command_token = cmd.name,
        .active = false,
    });
  }
}

void AppendModelItems(const CoreConfig& config, std::vector<PaletteItem>* items) {
  for (const auto& m : vinput::llm::LoadActiveModels(config)) {
    const std::string display = m.provider_id + " / " + m.model;
    items->push_back(PaletteItem{
        .kind = PaletteKind::CommandModel,
        .id = m.full_id,
        .title = display,
        .text = display,
        .extra = m.active_for_command ? _("Cmd-Model *") : _("Cmd-Model"),
        .search_text = m.full_id + " " + m.provider_id + " " + m.model + " model cmd",
        .provider_id = m.provider_id,
        .model_id = m.model,
        .command_token = {},
        .active = m.active_for_command,
    });
  }
}

#if VINPUT_ENABLE_LOCAL_ASR
std::string ResolveLocalProviderId(const CoreConfig& config) {
  for (const auto& prov : config.asr.providers) {
    if (const auto* local = std::get_if<LocalAsrProvider>(&prov)) {
      if (!local->id.empty()) {
        return local->id;
      }
    }
  }
  return "sherpa-onnx";
}
#endif

void AppendAsrItems(const CoreConfig& config, const vinput::registry::I18nMap& i18n_map,
                    std::vector<PaletteItem>* items) {
#if VINPUT_ENABLE_LOCAL_ASR
  const std::string local_provider_id = ResolveLocalProviderId(config);
  const bool local_active =
      config.asr.activeProvider.empty() || config.asr.activeProvider == local_provider_id;
  const ModelManager model_mgr;
  for (const auto& m : model_mgr.ListDetailed(CoreConfigView(config).PreferredLocalModel())) {
    if (m.state == ModelState::Broken) {
      continue;
    }
    const bool active = local_active && (m.state == ModelState::Active);
    const std::string display = vinput::registry::LookupTitle(i18n_map, m.id);
    items->push_back(PaletteItem{
        .kind = PaletteKind::Asr,
        .id = m.id,
        .title = display,
        .text = display,
        .extra = active ? _("ASR *") : _("ASR"),
        .search_text = m.id + " " + display + " asr",
        .provider_id = local_provider_id,
        .model_id = m.id,
        .command_token = {},
        .active = active,
    });
  }
#endif
  for (const auto& prov : config.asr.providers) {
    if (std::holds_alternative<LocalAsrProvider>(prov)) {
      continue;
    }
    const std::string pid = AsrProviderId(prov);
    if (pid.empty()) {
      continue;
    }
    const bool active = (pid == config.asr.activeProvider);
    const std::string title = vinput::registry::LookupTitle(i18n_map, pid);
    items->push_back(PaletteItem{
        .kind = PaletteKind::Asr,
        .id = pid,
        .title = title,
        .text = title,
        .extra = active ? _("ASR *") : _("ASR"),
        .search_text = pid + " " + title + " asr",
        .provider_id = pid,
        .model_id = {},
        .command_token = {},
        .active = active,
    });
  }
}

void AppendSceneItems(const CoreConfig& config, std::vector<PaletteItem>* items) {
  for (const auto& scene : config.scenes.definitions) {
    const bool active = (scene.id == config.scenes.activeScene);
    const std::string label = vinput::scene::DisplayLabel(scene);
    items->push_back(PaletteItem{
        .kind = PaletteKind::Scene,
        .id = scene.id,
        .title = label,
        .text = label,
        .extra = active ? _("Scene *") : _("Scene"),
        .search_text = scene.id + " " + label + " scene",
        .provider_id = {},
        .model_id = {},
        .command_token = {},
        .active = active,
    });
  }
}

void AppendClientGroup(const std::vector<ClientSpec>& clients, bool is_trigger,
                       const std::unordered_map<std::string, vinput::dbus::ClientStatus>& statuses,
                       const vinput::registry::I18nMap& i18n_map, std::vector<PaletteItem>* items) {
  for (const auto& client : clients) {
    bool running = false;
    pid_t pid = -1;
    if (const auto it = statuses.find(client.id); it != statuses.end()) {
      running = it->second.running;
      pid = static_cast<pid_t>(it->second.pid);
    } else {
      pid = vinput::client::GetPid(client.id);
      running = (pid > 0);
    }
    const std::string title = vinput::registry::LookupTitle(i18n_map, client.id);
    std::string status = _("stopped");
    if (running) {
      status = (pid > 0) ? fmt::sprintf(_("running (%d)"), pid) : _("running");
    }
    if (client.autoStart) {
      status += _(" [autostart]");
    }
    const std::string tag = is_trigger ? _("[Trigger]") : _("[Receiver]");
    items->push_back(PaletteItem{
        .kind = PaletteKind::Process,
        .id = client.id,
        .title = title,
        .text = tag + " " + title,
        .extra = std::move(status),
        .search_text = client.id + " " + title + (is_trigger ? " trigger proc" : " receiver proc"),
        .provider_id = {},
        .model_id = {},
        .command_token = {},
        .active = running,
    });
  }
}

PaletteActionResult ExecuteAsr(const PaletteItem& item, DbusClient* dbus_client) {
  auto config = LoadCoreConfig();
#if !VINPUT_ENABLE_LOCAL_ASR
  const auto* prov = CoreConfigView(config).AsrProvider(item.provider_id);
  if (prov && std::holds_alternative<LocalAsrProvider>(*prov)) {
    const std::string title = (item.model_id.empty() && !item.title.empty())
                                  ? item.title
                                  : vinput::registry::LoadCachedTitle(item.provider_id);
    return {true,
            true,
            {},
            fmt::sprintf(_("ASR provider '%s' is a local provider, which is not "
                           "supported in this Lite build."),
                         title.c_str()),
            {}};
  }
#endif
  config.asr.activeProvider = item.provider_id;
  if (!item.model_id.empty()) {
    std::string err;
    if (!SetPreferredLocalModel(&config, item.model_id, &err)) {
      return {true, true, {}, err, {}};
    }
  }
  if (!SaveCoreConfig(config)) {
    return {true, true, {}, _("Failed to save ASR config."), {}};
  }
  if (dbus_client) {
    std::string reload_err;
    if (!dbus_client->ReloadAsrBackend(&reload_err)) {
      return {
          true, true, {}, reload_err.empty() ? _("Failed to reload ASR backend.") : reload_err, {}};
    }
  }
  return {
      true, false, {}, fmt::sprintf(_("ASR switch requested for '%s'."), item.title.c_str()), {}};
}

PaletteActionResult ExecuteProcess(const PaletteItem& item, DbusClient* dbus_client) {
  bool running = vinput::client::IsRunning(item.id);
  std::vector<vinput::dbus::ClientStatus> statuses;
  if (dbus_client && dbus_client->GetClientStatuses(&statuses)) {
    const auto it = std::ranges::find_if(statuses, [&](const auto& s) { return s.id == item.id; });
    if (it != statuses.end()) {
      running = it->running;
    }
  }
  std::string err;
  if (running) {
    if (!dbus_client || !dbus_client->StopClient(item.id, &err)) {
      return {true, true, {}, err.empty() ? _("Failed to stop client.") : err, {}};
    }
    return {true, false, {}, fmt::sprintf(_("Client '%s' stopped."), item.title.c_str()), {}};
  }
  if (!dbus_client || !dbus_client->StartClient(item.id, &err)) {
    return {true, true, {}, err.empty() ? _("Failed to start client.") : err, {}};
  }
  return {true, false, {}, fmt::sprintf(_("Client '%s' started."), item.title.c_str()), {}};
}

struct Utf8Glyph {
  std::string_view slice;
  int width = 1;
};

struct CodepointRange {
  std::uint32_t lo;
  std::uint32_t hi;
};

constexpr CodepointRange kWideRanges[] = {
    {0x1100U, 0x115FU}, {0x2E80U, 0xA4CFU}, {0xAC00U, 0xD7A3U},
    {0xF900U, 0xFAFFU}, {0xFE10U, 0xFE19U}, {0xFE30U, 0xFE6FU},
    {0xFF00U, 0xFF60U}, {0xFFE0U, 0xFFE6U}, {0x20000U, 0x3FFFDU},
};

int CodepointDisplayWidth(std::uint32_t cp) noexcept {
  if (cp == 0U) {
    return 0;
  }
  for (const auto& r : kWideRanges) {
    if (cp >= r.lo && cp <= r.hi) {
      return 2;
    }
  }
  return 1;
}

std::uint32_t DecodeUtf8Codepoint(std::string_view glyph) noexcept {
  const auto b0 = static_cast<unsigned char>(glyph[0]);
  if (glyph.size() == 1 || (b0 & 0x80U) == 0U) {
    return b0;
  }
  if (glyph.size() == 2) {
    return ((static_cast<std::uint32_t>(b0 & 0x1FU)) << 6U) |
           static_cast<std::uint32_t>(static_cast<unsigned char>(glyph[1]) & 0x3FU);
  }
  if (glyph.size() == 3) {
    return ((static_cast<std::uint32_t>(b0 & 0x0FU)) << 12U) |
           ((static_cast<std::uint32_t>(static_cast<unsigned char>(glyph[1]) & 0x3FU)) << 6U) |
           static_cast<std::uint32_t>(static_cast<unsigned char>(glyph[2]) & 0x3FU);
  }
  return ((static_cast<std::uint32_t>(b0 & 0x07U)) << 18U) |
         ((static_cast<std::uint32_t>(static_cast<unsigned char>(glyph[1]) & 0x3FU)) << 12U) |
         ((static_cast<std::uint32_t>(static_cast<unsigned char>(glyph[2]) & 0x3FU)) << 6U) |
         static_cast<std::uint32_t>(static_cast<unsigned char>(glyph[3]) & 0x3FU);
}

std::vector<Utf8Glyph> SplitUtf8Glyphs(std::string_view text) {
  std::vector<Utf8Glyph> glyphs;
  std::size_t i = 0;
  while (i < text.size()) {
    std::size_t len = 1;
    const auto lead = static_cast<unsigned char>(text[i]);
    if ((lead & 0xE0U) == 0xC0U) {
      len = 2;
    } else if ((lead & 0xF0U) == 0xE0U) {
      len = 3;
    } else if ((lead & 0xF8U) == 0xF0U) {
      len = 4;
    }
    len = std::min(len, text.size() - i);
    const std::string_view slice = text.substr(i, len);
    glyphs.push_back({slice, CodepointDisplayWidth(DecodeUtf8Codepoint(slice))});
    i += len;
  }
  return glyphs;
}

bool IsItemVisible(const PaletteItem& item, const ParsedQuery& parsed, std::string_view raw_query) {
  if (item.kind == PaletteKind::CommandEntry) {
    if (raw_query.empty()) {
      return true;
    }
    return parsed.slash_mode && !parsed.command && MatchesTerms(item.search_text, parsed.terms);
  }
  if (raw_query.empty()) {
    return false;
  }
  if (parsed.command) {
    return item.kind == parsed.command->target && MatchesTerms(item.search_text, parsed.terms);
  }
  return !parsed.slash_mode && MatchesTerms(item.search_text, parsed.terms);
}

} // namespace

void PaletteState::Reload(const std::vector<vinput::dbus::ClientStatus>* cached_statuses) {
  items_.clear();
  AppendCommandEntries(&items_);

  const auto config = LoadCoreConfig();
  const auto i18n_map =
      vinput::registry::LoadMergedCachedI18nMap(vinput::registry::DetectPreferredLocale(), nullptr);

  AppendModelItems(config, &items_);
  AppendAsrItems(config, i18n_map, &items_);
  AppendSceneItems(config, &items_);

  std::unordered_map<std::string, vinput::dbus::ClientStatus> status_map;
  if (cached_statuses) {
    for (const auto& st : *cached_statuses) {
      status_map.emplace(st.id, st);
    }
  }
  AppendClientGroup(config.triggers, true, status_map, i18n_map, &items_);
  AppendClientGroup(config.receivers, false, status_map, i18n_map, &items_);
  RefreshFilter();
}

void PaletteState::SetQuery(std::string query) {
  query_ = std::move(query);
  RefreshFilter();
}

void PaletteState::Clear() {
  query_.clear();
  filtered_indices_.clear();
}

void PaletteState::RefreshFilter() {
  const ParsedQuery parsed = ParseQuery(query_);
  filtered_indices_.clear();
  for (std::size_t i = 0; i < items_.size(); ++i) {
    if (IsItemVisible(items_[i], parsed, query_)) {
      filtered_indices_.push_back(i);
    }
  }
}

const PaletteItem* PaletteState::VisibleItem(std::size_t visible_index) const noexcept {
  if (visible_index >= filtered_indices_.size()) {
    return nullptr;
  }
  return &items_[filtered_indices_[visible_index]];
}

int PaletteState::ActiveVisibleIndex() const noexcept {
  for (std::size_t i = 0; i < filtered_indices_.size(); ++i) {
    if (items_[filtered_indices_[i]].active) {
      return static_cast<int>(i);
    }
  }
  return 0;
}

std::string PaletteState::MenuTitle() const {
  const ParsedQuery parsed = ParseQuery(query_);
  if (parsed.command) {
    const std::string title = _(parsed.command->title_msgid);
    if (!parsed.terms.empty()) {
      return title + ": " + parsed.terms;
    }
    return title;
  }
  if (!parsed.slash_mode && !parsed.terms.empty()) {
    return fmt::sprintf(_("Search: %s"), parsed.terms.c_str());
  }
  return _("Command Palette");
}

PaletteActionResult PaletteState::ExecuteVisible(std::size_t visible_index,
                                                 DbusClient* dbus_client) const {
  const PaletteItem* item = VisibleItem(visible_index);
  if (!item) {
    return {};
  }
  switch (item->kind) {
  case PaletteKind::CommandEntry:
    return {false, false, "/" + item->command_token + " ", {}, {}};
  case PaletteKind::Asr:
    return ExecuteAsr(*item, dbus_client);
  case PaletteKind::Scene: {
    auto config = LoadCoreConfig();
    config.scenes.activeScene = item->id;
    if (!SaveCoreConfig(config)) {
      return {true, true, {}, _("Failed to save scene config."), {}};
    }
    return {
        true, false, {}, fmt::sprintf(_("Scene switched to '%s'."), item->title.c_str()), item->id};
  }
  case PaletteKind::CommandModel: {
    auto config = LoadCoreConfig();
    std::string err;
    if (!vinput::llm::SetActiveCommandModel(&config, item->provider_id, item->model_id, &err)) {
      return {true, true, {}, err.empty() ? _("Failed to set command model.") : err, {}};
    }
    return {true,
            false,
            {},
            fmt::sprintf(_("Command model set to '%s / %s'."), item->provider_id.c_str(),
                         item->model_id.c_str()),
            {}};
  }
  case PaletteKind::Process:
    return ExecuteProcess(*item, dbus_client);
  }
  return {};
}

void PopLastUtf8Char(std::string* text) {
  if (!text || text->empty()) {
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

void AppendCodepointUtf8(std::uint32_t cp, std::string* out) {
  if (!out || cp < 0x20U || cp == 0x7FU || cp > 0x10FFFFU) {
    return;
  }
  if (cp <= 0x7FU) {
    out->push_back(static_cast<char>(cp));
  } else if (cp <= 0x7FFU) {
    out->push_back(static_cast<char>(0xC0U | (cp >> 6U)));
    out->push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
  } else if (cp <= 0xFFFFU) {
    out->push_back(static_cast<char>(0xE0U | (cp >> 12U)));
    out->push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
    out->push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
  } else {
    out->push_back(static_cast<char>(0xF0U | (cp >> 18U)));
    out->push_back(static_cast<char>(0x80U | ((cp >> 12U) & 0x3FU)));
    out->push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
    out->push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
  }
}

std::string FoldStreamingText(const std::string& text, int max_width) {
  if (max_width <= 3) {
    return text;
  }
  const auto glyphs = SplitUtf8Glyphs(text);
  int total_width = 0;
  for (const auto& g : glyphs) {
    total_width += g.width;
  }
  if (total_width <= max_width) {
    return text;
  }
  const int budget = max_width - 3;
  const int head_budget = budget / 3;
  const int tail_budget = budget - head_budget;

  std::size_t head_end = 0;
  int head_w = 0;
  while (head_end < glyphs.size() && head_w + glyphs[head_end].width <= head_budget) {
    head_w += glyphs[head_end].width;
    ++head_end;
  }
  std::size_t tail_start = glyphs.size();
  int tail_w = 0;
  while (tail_start > head_end && tail_w + glyphs[tail_start - 1].width <= tail_budget) {
    --tail_start;
    tail_w += glyphs[tail_start].width;
  }

  std::string out;
  out.reserve(text.size());
  for (std::size_t i = 0; i < head_end; ++i) {
    out.append(glyphs[i].slice);
  }
  out.append("...");
  for (std::size_t i = tail_start; i < glyphs.size(); ++i) {
    out.append(glyphs[i].slice);
  }
  return out;
}

} // namespace vinput::fcitx4
