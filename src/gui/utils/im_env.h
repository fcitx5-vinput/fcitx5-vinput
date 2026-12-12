#pragma once

#include <optional>
#include <string>

namespace vinput::gui {

struct ImEnvSnapshot {
  std::string qt_im_module;
  std::string xmodifiers;
  std::string wayland_display;
  std::string xdg_session_type;
  std::string qt_qpa_platform;
};

struct ActiveImBus {
  bool fcitx5 = false;
  bool fcitx4 = false;
  bool ibus = false;
};

struct ImEnvDecision {
  std::optional<std::string> qt_im_module;
  std::optional<std::string> xmodifiers;
};

bool NeedsImBusProbe(const ImEnvSnapshot& env);
ImEnvDecision ResolveImEnvironment(const ImEnvSnapshot& env, const ActiveImBus& bus);
std::optional<std::string> ExtractPlatformArg(int argc, const char* const* argv);
ActiveImBus ProbeActiveImBus();
void ApplyImEnvironment(int argc = 0, const char* const* argv = nullptr);

} // namespace vinput::gui
