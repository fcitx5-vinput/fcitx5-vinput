#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>

#include "common/config/core_config_types.h"
#include "common/dbus/dbus_interface.h"
#include "common/frontend/palette_core.h"
#include "common/frontend/preedit_format.h"
#include "common/frontend/tap_hold.h"

namespace {

using std::chrono::milliseconds;
using vinput::frontend::ComposeLivePreedit;
using vinput::frontend::EvaluateTapHoldTiming;
using vinput::frontend::LimitPreviewText;
using vinput::frontend::PopLastUtf8Char;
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

void TestPaletteUtils() {
  CoreConfig cfg;
  Expect(ResolveLocalAsrProviderId(cfg) == "sherpa-onnx",
         "Empty providers falls back to sherpa-onnx");

  LocalAsrProvider custom;
  custom.id = "my-local-asr";
  cfg.asr.providers.emplace_back(custom);
  Expect(ResolveLocalAsrProviderId(cfg) == "my-local-asr",
         "Custom local ASR provider ID must be preserved");

  LocalAsrProvider second;
  second.id = "sherpa-onnx";
  cfg.asr.providers.emplace_back(second);
  cfg.asr.activeProvider = "sherpa-onnx";
  Expect(ResolveLocalAsrProviderId(cfg) == "sherpa-onnx",
         "Active local ASR provider ID takes precedence over first local provider");

  std::string text = "ab中";
  PopLastUtf8Char(&text);
  Expect(text == "ab", "PopLastUtf8Char removes full multi-byte UTF-8 char");
  PopLastUtf8Char(&text);
  Expect(text == "a", "PopLastUtf8Char removes ASCII char");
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
  TestPaletteUtils();
  TestPreeditFormatting();
  std::cout << "test_frontend_core passed\n";
  return 0;
}
