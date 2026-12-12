#include "utils/im_env.h"

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <stdlib.h>
#include <string>
#include <string_view>
#include <systemd/sd-bus.h>

namespace vinput::gui {

namespace {

constexpr std::uint64_t kProbeTimeoutUsec = 200ULL * 1000ULL;

struct SdBusDeleter {
  void operator()(sd_bus* bus) const noexcept {
    if (bus != nullptr) {
      sd_bus_flush_close_unref(bus);
    }
  }
};

struct SdBusMessageDeleter {
  void operator()(sd_bus_message* msg) const noexcept {
    if (msg != nullptr) {
      sd_bus_message_unref(msg);
    }
  }
};

using BusPtr = std::unique_ptr<sd_bus, SdBusDeleter>;
using MessagePtr = std::unique_ptr<sd_bus_message, SdBusMessageDeleter>;

std::string ToLowerAscii(std::string_view input) {
  std::string out;
  out.reserve(input.size());
  for (const unsigned char ch : input) {
    out.push_back(static_cast<char>(std::tolower(ch)));
  }
  return out;
}

std::string ReadEnv(const char* name) {
  const char* val = std::getenv(name);
  return (val != nullptr) ? std::string(val) : std::string();
}

bool IsForcedXcbPlatform(std::string_view qt_qpa_platform) {
  if (qt_qpa_platform.empty()) {
    return false;
  }
  const std::size_t sep = qt_qpa_platform.find_first_of(";,:");
  const std::string_view first =
      (sep == std::string_view::npos) ? qt_qpa_platform : qt_qpa_platform.substr(0, sep);
  return ToLowerAscii(first) == "xcb";
}

bool IsNativeWaylandSession(const ImEnvSnapshot& env) {
  if (IsForcedXcbPlatform(env.qt_qpa_platform)) {
    return false;
  }
  return !env.wayland_display.empty() || ToLowerAscii(env.xdg_session_type) == "wayland";
}

std::optional<std::string> NormalizeKnownImName(std::string_view raw) {
  const std::string lower = ToLowerAscii(raw);
  if (lower == "fcitx" || lower == "fcitx5") {
    return std::string("fcitx");
  }
  if (lower == "ibus") {
    return std::string("ibus");
  }
  return std::nullopt;
}

std::optional<std::string> ExtractImFromXmodifiers(std::string_view xmodifiers) {
  const std::size_t pos = xmodifiers.find("@im=");
  if (pos == std::string_view::npos) {
    return std::nullopt;
  }
  std::string_view rest = xmodifiers.substr(pos + 4);
  const std::size_t end = rest.find_first_of(" \t\r\n@");
  if (end != std::string_view::npos) {
    rest = rest.substr(0, end);
  }
  return NormalizeKnownImName(rest);
}

bool HasBusOwner(sd_bus* bus, const char* bus_name) {
  sd_bus_message* raw_call = nullptr;
  int ret = sd_bus_message_new_method_call(bus, &raw_call, "org.freedesktop.DBus",
                                           "/org/freedesktop/DBus", "org.freedesktop.DBus",
                                           "NameHasOwner");
  const MessagePtr call(raw_call);
  if (ret < 0 || !call) {
    return false;
  }
  ret = sd_bus_message_append(call.get(), "s", bus_name);
  if (ret < 0) {
    return false;
  }
  sd_bus_error error = SD_BUS_ERROR_NULL;
  sd_bus_message* raw_reply = nullptr;
  ret = sd_bus_call(bus, call.get(), kProbeTimeoutUsec, &error, &raw_reply);
  sd_bus_error_free(&error);
  const MessagePtr reply(raw_reply);
  if (ret < 0 || !reply) {
    return false;
  }
  int has_owner = 0;
  if (sd_bus_message_read(reply.get(), "b", &has_owner) < 0) {
    return false;
  }
  return has_owner != 0;
}

} // namespace

bool NeedsImBusProbe(const ImEnvSnapshot& env) {
  if (IsNativeWaylandSession(env)) {
    return false;
  }
  return env.qt_im_module.empty() && env.xmodifiers.empty();
}

ImEnvDecision ResolveImEnvironment(const ImEnvSnapshot& env, const ActiveImBus& bus) {
  ImEnvDecision decision;
  if (IsNativeWaylandSession(env)) {
    return decision;
  }
  if (!env.qt_im_module.empty() && !env.xmodifiers.empty()) {
    return decision;
  }

  if (!env.xmodifiers.empty()) {
    if (env.qt_im_module.empty()) {
      decision.qt_im_module = ExtractImFromXmodifiers(env.xmodifiers);
    }
    return decision;
  }

  if (!env.qt_im_module.empty()) {
    if (const auto normalized = NormalizeKnownImName(env.qt_im_module)) {
      decision.xmodifiers = "@im=" + *normalized;
    }
    return decision;
  }

  if (bus.fcitx5 || bus.fcitx4) {
    decision.qt_im_module = "fcitx";
    decision.xmodifiers = "@im=fcitx";
  } else if (bus.ibus) {
    decision.qt_im_module = "ibus";
    decision.xmodifiers = "@im=ibus";
  }
  return decision;
}

std::optional<std::string> ExtractPlatformArg(int argc, const char* const* argv) {
  if (argc <= 1 || argv == nullptr) {
    return std::nullopt;
  }
  std::optional<std::string> platform;
  for (int i = 1; i < argc; ++i) {
    if (argv[i] == nullptr) {
      continue;
    }
    const std::string_view arg(argv[i]);
    if (arg == "--") {
      break;
    }
    if ((arg == "-platform" || arg == "--platform") && i + 1 < argc && argv[i + 1] != nullptr) {
      platform = std::string(argv[++i]);
      continue;
    }
    constexpr std::string_view kShortPrefix = "-platform=";
    constexpr std::string_view kLongPrefix = "--platform=";
    if (arg.starts_with(kShortPrefix)) {
      platform = std::string(arg.substr(kShortPrefix.size()));
    } else if (arg.starts_with(kLongPrefix)) {
      platform = std::string(arg.substr(kLongPrefix.size()));
    }
  }
  return platform;
}

ActiveImBus ProbeActiveImBus() {
  ActiveImBus result;
  sd_bus* raw_bus = nullptr;
  if (sd_bus_open_user(&raw_bus) < 0 || raw_bus == nullptr) {
    return result;
  }
  const BusPtr bus(raw_bus);
  result.fcitx5 = HasBusOwner(bus.get(), "org.fcitx.Fcitx5");
  result.fcitx4 = HasBusOwner(bus.get(), "org.fcitx.Fcitx");
  result.ibus = HasBusOwner(bus.get(), "org.freedesktop.IBus");
  return result;
}

void ApplyImEnvironment(int argc, const char* const* argv) {
  const std::optional<std::string> cli_platform = ExtractPlatformArg(argc, argv);
  const ImEnvSnapshot env{
      .qt_im_module = ReadEnv("QT_IM_MODULE"),
      .xmodifiers = ReadEnv("XMODIFIERS"),
      .wayland_display = ReadEnv("WAYLAND_DISPLAY"),
      .xdg_session_type = ReadEnv("XDG_SESSION_TYPE"),
      .qt_qpa_platform = cli_platform.has_value() ? *cli_platform : ReadEnv("QT_QPA_PLATFORM"),
  };
  const ActiveImBus bus = NeedsImBusProbe(env) ? ProbeActiveImBus() : ActiveImBus{};
  const ImEnvDecision decision = ResolveImEnvironment(env, bus);
  if (decision.qt_im_module.has_value()) {
    setenv("QT_IM_MODULE", decision.qt_im_module->c_str(), 0);
  }
  if (decision.xmodifiers.has_value()) {
    setenv("XMODIFIERS", decision.xmodifiers->c_str(), 0);
  }
}

} // namespace vinput::gui
