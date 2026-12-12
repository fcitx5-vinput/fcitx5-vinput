#include <cstdio>
#include <cstdlib>

#include "utils/im_env.h"

namespace {

using vinput::gui::ActiveImBus;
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

void TestPreservesExplicitSessionEnv() {
  const ImEnvSnapshot env{
      .qt_im_module = "ibus",
      .xmodifiers = "@im=ibus",
      .xdg_session_type = "x11",
  };
  TEST_ASSERT(!NeedsImBusProbe(env));
  const ImEnvDecision d = ResolveImEnvironment(env, ActiveImBus{.fcitx5 = true});
  TEST_ASSERT(!d.qt_im_module.has_value());
  TEST_ASSERT(!d.xmodifiers.has_value());
}

void TestWaylandNativeDoesNotForceImModule() {
  const ImEnvSnapshot wayland_type{.xdg_session_type = "wayland"};
  TEST_ASSERT(!NeedsImBusProbe(wayland_type));
  const ImEnvDecision d1 = ResolveImEnvironment(wayland_type, ActiveImBus{.fcitx5 = true});
  TEST_ASSERT(!d1.qt_im_module.has_value());
  TEST_ASSERT(!d1.xmodifiers.has_value());

  const ImEnvSnapshot wayland_display{.wayland_display = "wayland-0"};
  TEST_ASSERT(!NeedsImBusProbe(wayland_display));
  const ImEnvDecision d2 = ResolveImEnvironment(wayland_display, ActiveImBus{.ibus = true});
  TEST_ASSERT(!d2.qt_im_module.has_value());
  TEST_ASSERT(!d2.xmodifiers.has_value());
}

void TestWaylandWithForcedXcbProbesBus() {
  const ImEnvSnapshot env{
      .wayland_display = "wayland-0",
      .xdg_session_type = "wayland",
      .qt_qpa_platform = "xcb;wayland",
  };
  TEST_ASSERT(NeedsImBusProbe(env));
  const ImEnvDecision d = ResolveImEnvironment(env, ActiveImBus{.ibus = true});
  TEST_ASSERT(d.qt_im_module == "ibus");
  TEST_ASSERT(d.xmodifiers == "@im=ibus");
}

void TestInfersFromXmodifiersOrQtImModule() {
  const ImEnvSnapshot from_xmod_ibus{.xmodifiers = "@im=ibus", .xdg_session_type = "x11"};
  TEST_ASSERT(!NeedsImBusProbe(from_xmod_ibus));
  const ImEnvDecision d1 = ResolveImEnvironment(from_xmod_ibus, ActiveImBus{.fcitx5 = true});
  TEST_ASSERT(d1.qt_im_module == "ibus");
  TEST_ASSERT(!d1.xmodifiers.has_value());

  const ImEnvSnapshot from_xmod_fcitx5{.xmodifiers = "@im=fcitx5", .xdg_session_type = "x11"};
  const ImEnvDecision d2 = ResolveImEnvironment(from_xmod_fcitx5, ActiveImBus{});
  TEST_ASSERT(d2.qt_im_module == "fcitx");
  TEST_ASSERT(!d2.xmodifiers.has_value());

  const ImEnvSnapshot from_qt_ibus{.qt_im_module = "ibus", .xdg_session_type = "x11"};
  const ImEnvDecision d3 = ResolveImEnvironment(from_qt_ibus, ActiveImBus{.fcitx5 = true});
  TEST_ASSERT(!d3.qt_im_module.has_value());
  TEST_ASSERT(d3.xmodifiers == "@im=ibus");

  const ImEnvSnapshot from_unknown{.xmodifiers = "@im=xim", .xdg_session_type = "x11"};
  const ImEnvDecision d4 = ResolveImEnvironment(from_unknown, ActiveImBus{.fcitx5 = true});
  TEST_ASSERT(!d4.qt_im_module.has_value());
  TEST_ASSERT(!d4.xmodifiers.has_value());
}

void TestBusProbeSelectionAndNoHardcodedFallback() {
  const ImEnvSnapshot x11{.xdg_session_type = "x11"};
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

} // namespace

int main() {
  TestPreservesExplicitSessionEnv();
  TestWaylandNativeDoesNotForceImModule();
  TestWaylandWithForcedXcbProbesBus();
  TestInfersFromXmodifiersOrQtImModule();
  TestBusProbeSelectionAndNoHardcodedFallback();
  return 0;
}
