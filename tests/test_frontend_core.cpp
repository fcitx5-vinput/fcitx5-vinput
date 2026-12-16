#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <variant>

#include "common/config/core_config_types.h"
#include "common/dbus/dbus_interface.h"
#include "common/frontend/palette_core.h"
#include "common/frontend/preedit_format.h"
#include "common/frontend/tap_hold.h"
#include "common/scene/postprocess_scene.h"

namespace {

using std::chrono::milliseconds;
using vinput::frontend::ComposeLivePreedit;
using vinput::frontend::EvaluateTapHoldTiming;
using vinput::frontend::LimitPreviewText;
using vinput::frontend::PaletteActionOutcome;
using vinput::frontend::PaletteBackendOps;
using vinput::frontend::PaletteContinueQuery;
using vinput::frontend::PaletteKind;
using vinput::frontend::PaletteSession;
using vinput::frontend::ResolveLocalAsrProviderId;
using vinput::frontend::StatusPreeditText;
using vinput::frontend::TapHoldAction;
using vinput::frontend::TriggerMode;

void Expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

void TestTapHold() {
  Expect(EvaluateTapHoldTiming(TriggerMode::Hold, milliseconds(50)) == TapHoldAction::HoldStop,
         "Hold mode always stops on release");
  Expect(EvaluateTapHoldTiming(TriggerMode::Tap, milliseconds(500)) == TapHoldAction::TapToggle,
         "Tap mode always toggles on release");
  Expect(EvaluateTapHoldTiming(TriggerMode::Both, milliseconds(100)) == TapHoldAction::BothTapLock,
         "Both mode locks on short tap");
  Expect(EvaluateTapHoldTiming(TriggerMode::Both, milliseconds(200)) == TapHoldAction::HoldStop,
         "Both mode stops at threshold");
}

void TestResolveLocalProviderId() {
  CoreConfig cfg;
  Expect(ResolveLocalAsrProviderId(cfg) == "sherpa-onnx",
         "Empty providers falls back to sherpa-onnx");

  LocalAsrProvider custom;
  custom.id = "my-local-asr";
  cfg.asr.providers.emplace_back(custom);
  Expect(ResolveLocalAsrProviderId(cfg) == "my-local-asr",
         "Custom local ASR provider ID must be preserved");
}

void TestPaletteFilteringAndCommandEntry() {
  CoreConfig cfg;
  vinput::scene::Definition s1;
  s1.id = "raw";
  s1.label = "Raw";
  vinput::scene::Definition s2;
  s2.id = "polish";
  s2.label = "Polish Notes";
  cfg.scenes.definitions = {s1, s2};
  cfg.scenes.activeScene = "polish";

  PaletteSession session;
  session.ReloadFromConfig(cfg, nullptr);
  Expect(session.VisibleCount() == 4, "Empty query lists all 4 root commands");

  const PaletteActionOutcome outcome = session.ExecuteVisible(2, PaletteBackendOps{});
  const auto* cont = std::get_if<PaletteContinueQuery>(&outcome);
  Expect(cont != nullptr && cont->next_query == "/scene ",
         "Selecting /scene command entry advances query to '/scene '");

  session.SetQuery("/scene ");
  Expect(session.VisibleCount() == 2, "/scene lists both scenes");
  Expect(session.ActiveVisibleIndex() == 1, "Active scene index is highlighted");

  session.SetQuery("/s notes");
  Expect(session.VisibleCount() == 1, "Alias /s filters scenes by term");
  Expect(session.VisibleItem(0)->kind == PaletteKind::Scene, "Filtered item is Scene");
  Expect(session.VisibleItem(0)->id == "polish", "Filtered scene matches 'polish'");
}

void TestPreeditFormatting() {
  Expect(std::string(StatusPreeditText(vinput::dbus::Status::Idle, false)).empty(),
         "Idle preedit text is empty");
  Expect(!std::string(StatusPreeditText(vinput::dbus::Status::Recording, false)).empty(),
         "Recording preedit text is non-empty");
  Expect(ComposeLivePreedit("", "fallback", 10) == "fallback",
         "Empty transcript uses fallback text");

  const std::string cjk = "这是一段非常长的中文实时识别预览文本用于验证按视觉列宽折叠";
  const std::string folded = LimitPreviewText(cjk, 20);
  Expect(folded.find("...") != std::string::npos, "Long CJK text is folded with ellipsis");
  Expect(folded.size() < cjk.size(), "Folded text is shorter than original");
}

} // namespace

int main() {
  TestTapHold();
  TestResolveLocalProviderId();
  TestPaletteFilteringAndCommandEntry();
  TestPreeditFormatting();
  std::cout << "test_frontend_core passed\n";
  return 0;
}
