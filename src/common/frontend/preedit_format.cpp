#include "common/frontend/preedit_format.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <unicodelib.h>
#include <unicodelib_encodings.h>
#include <vector>

#include "common/dbus/dbus_interface.h"
#include "common/i18n.h"

namespace vinput::frontend {

namespace {

struct GraphemeSpan {
  std::size_t start;
  std::size_t length;
  std::size_t width;
};

std::vector<GraphemeSpan> ExtractGraphemes(const std::u32string& u32) {
  std::vector<GraphemeSpan> spans;
  std::size_t idx = 0;
  while (idx < u32.size()) {
    const auto len = unicode::grapheme_length(u32.data() + idx, u32.size() - idx);
    const auto width = static_cast<std::size_t>(
        std::max(0, unicode::width(u32.data() + idx, len, unicode::AmbiguousWidth::Wide)));
    spans.push_back(GraphemeSpan{.start = idx, .length = len, .width = width});
    idx += len;
  }
  return spans;
}

std::string EncodeSliceUtf8(const std::u32string& u32, std::size_t pos,
                            std::size_t count = std::u32string::npos) {
  const std::u32string sub = u32.substr(pos, count);
  std::string out;
  unicode::utf8::encode(sub.data(), sub.size(), out);
  return out;
}

std::string KeepTailWithinWidth(const std::u32string& u32, const std::vector<GraphemeSpan>& spans,
                                std::size_t max_width) {
  std::size_t used = 0;
  std::size_t start_idx = spans.size();
  for (std::size_t g = spans.size(); g > 0; --g) {
    if (used + spans[g - 1].width > max_width) {
      break;
    }
    used += spans[g - 1].width;
    start_idx = g - 1;
  }
  return (start_idx < spans.size()) ? EncodeSliceUtf8(u32, spans[start_idx].start) : std::string{};
}

std::string FoldHeadAndTail(const std::u32string& u32, const std::vector<GraphemeSpan>& spans,
                            std::size_t max_width, std::size_t ellipsis_width,
                            std::string_view ellipsis) {
  const std::size_t budget = max_width - ellipsis_width;
  std::size_t head_budget = std::max<std::size_t>(6, std::min<std::size_t>(14, budget / 4));
  if (head_budget >= budget) {
    head_budget = budget / 2;
  }
  const std::size_t tail_budget = budget - head_budget;

  std::size_t head_end = 0;
  std::size_t head_w = 0;
  while (head_end < spans.size() && head_w + spans[head_end].width <= head_budget) {
    head_w += spans[head_end].width;
    ++head_end;
  }

  std::size_t tail_start = spans.size();
  std::size_t tail_w = 0;
  while (tail_start > head_end && tail_w + spans[tail_start - 1].width <= tail_budget) {
    --tail_start;
    tail_w += spans[tail_start].width;
  }

  std::string out;
  if (head_end > 0) {
    const auto& last = spans[head_end - 1];
    out.append(EncodeSliceUtf8(u32, 0, last.start + last.length));
  }
  out.append(ellipsis);
  if (tail_start < spans.size()) {
    out.append(EncodeSliceUtf8(u32, spans[tail_start].start));
  }
  return out;
}

} // namespace

const char* StatusPreeditText(vinput::dbus::Status status, bool command_mode) {
  switch (status) {
  case vinput::dbus::Status::Starting:
    return _("... Starting ...");
  case vinput::dbus::Status::Recording:
    return command_mode ? _("... Commanding ...") : _("... Recording ...");
  case vinput::dbus::Status::Stopping:
  case vinput::dbus::Status::Inferring:
    return _("... Recognizing ...");
  case vinput::dbus::Status::Postprocessing:
    return command_mode ? _("... Applying command ... (Esc: Cancel)")
                        : _("... Postprocessing ... (Enter: Use raw ASR text, Esc: Cancel)");
  case vinput::dbus::Status::Idle:
  case vinput::dbus::Status::Error:
    return "";
  }
  return "";
}

std::string LimitPreviewText(std::string_view text, int max_display_width) {
  if (max_display_width <= 0 || text.empty()) {
    return std::string(text);
  }
  const auto max_width = static_cast<std::size_t>(max_display_width);
  std::u32string u32;
  unicode::utf8::decode(text.data(), text.size(), u32);
  const auto total_width =
      static_cast<std::size_t>(std::max(0, unicode::width(u32, unicode::AmbiguousWidth::Wide)));
  if (total_width <= max_width) {
    return std::string(text);
  }

  constexpr std::string_view kEllipsis = "...";
  constexpr std::size_t kEllipsisWidth = 3;
  const auto spans = ExtractGraphemes(u32);
  if (max_width <= kEllipsisWidth + 4) {
    return KeepTailWithinWidth(u32, spans, max_width);
  }
  return FoldHeadAndTail(u32, spans, max_width, kEllipsisWidth, kEllipsis);
}

std::string ComposeLivePreedit(const std::string& transcript_text, const std::string& fallback_text,
                               int max_display_width) {
  if (transcript_text.empty()) {
    return fallback_text;
  }
  return LimitPreviewText(transcript_text, max_display_width);
}

} // namespace vinput::frontend
