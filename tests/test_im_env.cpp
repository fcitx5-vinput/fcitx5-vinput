#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>

#include "utils/im_env.h"

namespace {

using vinput::gui::ActiveImBus;
using vinput::gui::ExtractPlatformArg;
using vinput::gui::ImEnvDecision;
using vinput::gui::ImEnvSnapshot;
using vinput::gui::NeedsImBusProbe;
using vinput::gui::ResolveImEnvironment;

void AssertTrue(bool condition, const char* message, const char* file, int line) {
  if (!condition) {
    std::fprintf(stderr, "Assertion failed: %s at %s:%d\n", message, file, line);
    std::abort();
  }
}

#define TEST_ASSERT(cond) AssertTrue((cond), #cond, __FILE__, __LINE__)

ImEnvSnapshot MakeEnv(std::string qt_im_module, std::string xmodifiers, std::string wayland_display,
                      std::string xdg_session_type, std::string qt_qpa_platform) {
  return ImEnvSnapshot{
      .qt_im_module = std::move(qt_im_module),
      .xmodifiers = std::move(xmodifiers),
      .wayland_display = std::move(wayland_display),
      .xdg_session_type = std::move(xdg_session_type),
      .qt_qpa_platform = std::move(qt_qpa_platform),
  };
}

void TestPreservesExplicitSessionEnv() {
  const ImEnvSnapshot env = MakeEnv("ibus", "@im=ibus", "", "x11", "");
  TEST_ASSERT(!NeedsImBusProbe(env));
  const ImEnvDecision d = ResolveImEnvironment(env, ActiveImBus{.fcitx5 = true});
  TEST_ASSERT(!d.qt_im_module.has_value());
  TEST_ASSERT(!d.xmodifiers.has_value());
}

void TestWaylandNativeDoesNotForceImModule() {
  const ImEnvSnapshot wayland_type = MakeEnv("", "", "", "wayland", "");
  TEST_ASSERT(!NeedsImBusProbe(wayland_type));
  const ImEnvDecision d1 = ResolveImEnvironment(wayland_type, ActiveImBus{.fcitx5 = true});
  TEST_ASSERT(!d1.qt_im_module.has_value());
  TEST_ASSERT(!d1.xmodifiers.has_value());

  const ImEnvSnapshot wayland_display = MakeEnv("", "", "wayland-0", "", "");
  TEST_ASSERT(!NeedsImBusProbe(wayland_display));
  const ImEnvDecision d2 = ResolveImEnvironment(wayland_display, ActiveImBus{.ibus = true});
  TEST_ASSERT(!d2.qt_im_module.has_value());
  TEST_ASSERT(!d2.xmodifiers.has_value());
}

void TestWaylandWithForcedXcbProbesBus() {
  const ImEnvSnapshot env_list = MakeEnv("", "", "wayland-0", "wayland", "xcb;wayland");
  TEST_ASSERT(NeedsImBusProbe(env_list));
  const ImEnvDecision d1 = ResolveImEnvironment(env_list, ActiveImBus{.ibus = true});
  TEST_ASSERT(d1.qt_im_module == "ibus");
  TEST_ASSERT(d1.xmodifiers == "@im=ibus");

  const ImEnvSnapshot env_colon = MakeEnv("", "", "wayland-0", "wayland", "xcb:screen=0");
  TEST_ASSERT(NeedsImBusProbe(env_colon));
  const ImEnvDecision d2 = ResolveImEnvironment(env_colon, ActiveImBus{.fcitx5 = true});
  TEST_ASSERT(d2.qt_im_module == "fcitx");
  TEST_ASSERT(d2.xmodifiers == "@im=fcitx");
}

void TestInfersFromXmodifiersOrQtImModule() {
  const ImEnvSnapshot from_xmod_ibus = MakeEnv("", "@im=ibus", "", "x11", "");
  TEST_ASSERT(!NeedsImBusProbe(from_xmod_ibus));
  const ImEnvDecision d1 = ResolveImEnvironment(from_xmod_ibus, ActiveImBus{.fcitx5 = true});
  TEST_ASSERT(d1.qt_im_module == "ibus");
  TEST_ASSERT(!d1.xmodifiers.has_value());

  const ImEnvSnapshot from_xmod_fcitx5 = MakeEnv("", "@im=fcitx5", "", "x11", "");
  const ImEnvDecision d2 = ResolveImEnvironment(from_xmod_fcitx5, ActiveImBus{});
  TEST_ASSERT(d2.qt_im_module == "fcitx");
  TEST_ASSERT(!d2.xmodifiers.has_value());

  const ImEnvSnapshot from_qt_ibus = MakeEnv("ibus", "", "", "x11", "");
  const ImEnvDecision d3 = ResolveImEnvironment(from_qt_ibus, ActiveImBus{.fcitx5 = true});
  TEST_ASSERT(!d3.qt_im_module.has_value());
  TEST_ASSERT(d3.xmodifiers == "@im=ibus");

  const ImEnvSnapshot from_unknown = MakeEnv("", "@im=xim", "", "x11", "");
  const ImEnvDecision d4 = ResolveImEnvironment(from_unknown, ActiveImBus{.fcitx5 = true});
  TEST_ASSERT(!d4.qt_im_module.has_value());
  TEST_ASSERT(!d4.xmodifiers.has_value());
}

void TestBusProbeSelectionAndNoHardcodedFallback() {
  const ImEnvSnapshot x11 = MakeEnv("", "", "", "x11", "");
  TEST_ASSERT(NeedsImBusProbe(x11));

  const ImEnvDecision d_fcitx5 = ResolveImEnvironment(x11, ActiveImBus{.fcitx5 = true});
  TEST_ASSERT(d_fcitx5.qt_im_module == "fcitx");
  TEST_ASSERT(d_fcitx5.xmodifiers == "@im=fcitx");

  const ImEnvDecision d_fcitx4 = ResolveImEnvironment(x11, ActiveImBus{.fcitx4 = true});
  TEST_ASSERT(d_fcitx4.qt_im_module == "fcitx");
  TEST_ASSERT(d_fcitx4.xmodifiers == "@im=fcitx");

  const ImEnvDecision d_ibus = ResolveImEnvironment(x11, ActiveImBus{.ibus = true});
  TEST_ASSERT(d_ibus.qt_im_module == "ibus");
  TEST_ASSERT(d_ibus.xmodifiers == "@im=ibus");

  const ImEnvDecision d_none = ResolveImEnvironment(x11, ActiveImBus{});
  TEST_ASSERT(!d_none.qt_im_module.has_value());
  TEST_ASSERT(!d_none.xmodifiers.has_value());
}

void TestExtractPlatformArg() {
  const std::array<const char*, 3> argv1 = {"vinput-gui", "-platform", "xcb"};
  TEST_ASSERT(ExtractPlatformArg(static_cast<int>(argv1.size()), argv1.data()) == "xcb");

  const std::array<const char*, 5> argv2 = {"vinput-gui", "-platform", "wayland", "--platform",
                                            "xcb:0"};
  TEST_ASSERT(ExtractPlatformArg(static_cast<int>(argv2.size()), argv2.data()) == "xcb:0");

  const std::array<const char*, 4> argv3 = {"vinput-gui", "--", "-platform", "xcb"};
  TEST_ASSERT(ExtractPlatformArg(static_cast<int>(argv3.size()), argv3.data()) == "xcb");

  const std::array<const char*, 3> argv4 = {"vinput-gui", "-platform=wayland", "--platform=xcb"};
  TEST_ASSERT(!ExtractPlatformArg(static_cast<int>(argv4.size()), argv4.data()).has_value());
}

} // namespace

int main() {
  TestPreservesExplicitSessionEnv();
  TestWaylandNativeDoesNotForceImModule();
  TestWaylandWithForcedXcbProbesBus();
  TestInfersFromXmodifiersOrQtImModule();
  TestBusProbeSelectionAndNoHardcodedFallback();
  TestExtractPlatformArg();
  return 0;
}
