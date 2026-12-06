#include "common/asr/bpe_vocab_exporter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fast_float/fast_float.h>
#include <filesystem>
#include <fmt/base.h>
#include <fstream>
#include <ios>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "common/utils/expected.h"
#include "common/utils/file_utils.h"

namespace {

constexpr std::uintmax_t kMaxSentencePieceModelBytes = 64ULL * 1024 * 1024;
constexpr std::uintmax_t kMaxBpeVocabularyBytes = 256ULL * 1024 * 1024;
constexpr std::size_t kMaxPieceCount = 1000000;
constexpr std::size_t kMaxPieceBytes = 1024ULL * 1024;
constexpr std::size_t kInitialVocabBufferSize = 64ULL * 1024;

class ByteReader {
public:
  constexpr explicit ByteReader(std::span<const std::byte> buffer) noexcept : buffer_(buffer) {}

  [[nodiscard]] constexpr bool Empty() const noexcept { return buffer_.empty(); }
  [[nodiscard]] constexpr std::size_t Remaining() const noexcept { return buffer_.size(); }
  [[nodiscard]] constexpr std::span<const std::byte> RemainingSpan() const noexcept {
    return buffer_;
  }

  std::optional<std::uint64_t> ReadVarint() noexcept {
    std::uint64_t result = 0;
    for (int shift = 0; shift < 64; shift += 7) {
      if (buffer_.empty()) {
        return std::nullopt;
      }
      const auto byte = static_cast<std::uint8_t>(buffer_.front());
      buffer_ = buffer_.subspan(1);
      if (shift == 63 && (byte & 0x7f) > 1) {
        return std::nullopt;
      }
      result |= static_cast<std::uint64_t>(byte & 0x7f) << shift;
      if ((byte & 0x80) == 0) {
        return result;
      }
    }
    return std::nullopt;
  }

  std::optional<std::span<const std::byte>> ReadLengthDelimited() noexcept {
    const auto len = ReadVarint();
    if (!len.has_value() || *len > buffer_.size()) {
      return std::nullopt;
    }
    const auto count = static_cast<std::size_t>(*len);
    const auto sub = buffer_.first(count);
    buffer_ = buffer_.subspan(count);
    return sub;
  }

  std::optional<std::uint32_t> ReadFixed32() noexcept {
    if (buffer_.size() < 4) {
      return std::nullopt;
    }
    const auto b0 = static_cast<std::uint32_t>(static_cast<std::uint8_t>(buffer_[0]));
    const auto b1 = static_cast<std::uint32_t>(static_cast<std::uint8_t>(buffer_[1]));
    const auto b2 = static_cast<std::uint32_t>(static_cast<std::uint8_t>(buffer_[2]));
    const auto b3 = static_cast<std::uint32_t>(static_cast<std::uint8_t>(buffer_[3]));
    buffer_ = buffer_.subspan(4);
    return b0 | (b1 << 8) | (b2 << 16) | (b3 << 24);
  }

  std::optional<float> ReadFloat() noexcept {
    const auto bits = ReadFixed32();
    if (!bits.has_value()) {
      return std::nullopt;
    }
    float value = 0.0F;
    std::memcpy(&value, &*bits, sizeof(value));
    return value;
  }

  bool Skip(std::size_t count) noexcept {
    if (buffer_.size() < count) {
      return false;
    }
    buffer_ = buffer_.subspan(count);
    return true;
  }

  bool SkipField(std::uint32_t wire_type) noexcept {
    switch (wire_type) {
    case 0:
      return ReadVarint().has_value();
    case 1:
      return Skip(8);
    case 2:
      return ReadLengthDelimited().has_value();
    case 5:
      return Skip(4);
    default:
      return false;
    }
  }

private:
  std::span<const std::byte> buffer_;
};

} // namespace

namespace vinput::asr {

namespace {

// Reads one protobuf field of a piece record. Malformed input produces an
// error; *found_piece is set when the piece text itself was read.
vinput::Expected<void> ReadPieceField(ByteReader& reader, SentencePieceRecord& record,
                                      bool* found_piece) {
  const auto key = reader.ReadVarint();
  if (!key.has_value()) {
    return vinput::UnexpectedError("invalid field key in piece record");
  }
  const auto field = static_cast<std::uint32_t>(*key >> 3);
  const auto wire = static_cast<std::uint32_t>(*key & 7);
  if (field == 1 && wire == 2) {
    const auto value = reader.ReadLengthDelimited();
    if (!value.has_value()) {
      return vinput::UnexpectedError("invalid length-delimited string in piece record");
    }
    record.piece.clear();
    record.piece.reserve(value->size());
    std::ranges::transform(*value, std::back_inserter(record.piece),
                           [](std::byte b) { return static_cast<char>(b); });
    *found_piece = true;
  } else if (field == 2 && wire == 5) {
    const auto score = reader.ReadFloat();
    if (!score.has_value()) {
      return vinput::UnexpectedError("invalid float score in piece record");
    }
    record.score = *score;
  } else if (!reader.SkipField(wire)) {
    return vinput::UnexpectedError("unsupported wire type in piece record");
  }
  return {};
}

} // namespace

Expected<SentencePieceRecord> ParseSentencePiece(std::span<const std::byte> message) {
  ByteReader reader(message);
  SentencePieceRecord record;
  bool found_piece = false;
  while (!reader.Empty()) {
    if (auto res = ReadPieceField(reader, record, &found_piece); !res) {
      return UnexpectedError(res.error());
    }
  }
  if (!found_piece) {
    return UnexpectedError("missing piece text in piece record");
  }
  return record;
}

} // namespace vinput::asr

namespace {

// Renders one validated piece/score pair as a vocabulary line. Rejects records
// whose text cannot survive the tab-separated vocabulary format.
vinput::Expected<std::string> RenderPieceLine(std::string_view piece, float score) {
  if (piece.empty() || piece.size() > kMaxPieceBytes || !std::isfinite(score) ||
      piece.find_first_of("\t\r\n") != std::string_view::npos) {
    return vinput::UnexpectedError("unsupported SentencePiece piece record");
  }
  std::string line;
  fmt::format_to(std::back_inserter(line), "{}\t{}\n", piece, score);
  return line;
}

// Reads one protobuf field of the ModelProto. A piece record (field 1, wire 2)
// is validated, rendered and appended to `output`; every other field is
// skipped. `piece_count` counts rendered records for the caller's limit check.
vinput::Expected<void> HandleModelProtoField(ByteReader& reader, std::string& output,
                                             std::size_t& piece_count,
                                             const std::string& model_path) {
  const auto key = reader.ReadVarint();
  if (!key.has_value()) {
    return vinput::UnexpectedError("invalid SentencePiece ModelProto: " + model_path);
  }
  const auto field = static_cast<std::uint32_t>(*key >> 3);
  const auto wire = static_cast<std::uint32_t>(*key & 7);
  if (field == 1 && wire == 2) {
    const auto message = reader.ReadLengthDelimited();
    if (!message.has_value()) {
      return vinput::UnexpectedError("invalid SentencePiece piece record: " + model_path);
    }
    auto record = vinput::asr::ParseSentencePiece(*message);
    if (!record) {
      return vinput::UnexpectedError("invalid SentencePiece piece record (" + record.error() +
                                     ") in: " + model_path);
    }
    auto line = RenderPieceLine(record->piece, record->score);
    if (!line) {
      return vinput::UnexpectedError(line.error() + " in: " + model_path);
    }
    output += *line;
    ++piece_count;
  } else if (!reader.SkipField(wire)) {
    return vinput::UnexpectedError("unsupported SentencePiece ModelProto field in: " + model_path);
  }
  return {};
}

struct VocabPieceView {
  std::string_view piece;
  float score{0.0F};
};

// Validates one "piece<TAB>score" line from the text vocabulary and returns the
// piece slice and score. The score is checked with fast_float::from_chars and
// must parse the whole line tail.
vinput::Expected<VocabPieceView> ParseVocabLine(std::string& line, std::size_t& piece_count) {
  if (!line.empty() && line.back() == '\r') {
    line.pop_back();
  }
  const auto tab = line.find('\t');
  if (tab == std::string::npos || tab == 0 || tab + 1 >= line.size() || tab > kMaxPieceBytes) {
    return vinput::UnexpectedError("invalid BPE vocabulary line");
  }
  const std::string_view line_view(line);
  const std::string_view score_text = line_view.substr(tab + 1);
  float score = 0.0F;
  const auto [ptr, ec] =
      fast_float::from_chars(score_text.data(), score_text.data() + score_text.size(), score);
  if (ec != std::errc{} || ptr != score_text.data() + score_text.size() || !std::isfinite(score)) {
    return vinput::UnexpectedError("invalid BPE vocabulary score");
  }
  if (++piece_count > kMaxPieceCount) {
    return vinput::UnexpectedError("BPE vocabulary has too many pieces");
  }
  return VocabPieceView{.piece = line_view.substr(0, tab), .score = score};
}

template <typename PieceCallback>
vinput::Expected<void> ReadBpeVocabulary(const std::filesystem::path& vocab_path,
                                         const PieceCallback& on_piece) {
  std::error_code size_error;
  const auto vocab_size = std::filesystem::file_size(vocab_path, size_error);
  if (size_error) {
    return vinput::UnexpectedError("failed to inspect BPE vocabulary: " + size_error.message());
  }
  if (vocab_size == 0 || vocab_size > kMaxBpeVocabularyBytes) {
    return vinput::UnexpectedError("BPE vocabulary is empty or exceeds 256 MiB: " +
                                   vocab_path.string());
  }

  std::ifstream input(vocab_path, std::ios::binary);
  if (!input) {
    return vinput::UnexpectedError("failed to open BPE vocabulary: " + vocab_path.string());
  }

  std::string line;
  std::size_t piece_count = 0;
  while (std::getline(input, line)) {
    auto entry = ParseVocabLine(line, piece_count);
    if (!entry) {
      return vinput::UnexpectedError(entry.error() + " in: " + vocab_path.string());
    }
    on_piece(entry->piece, entry->score);
  }
  if ((!input.good() && !input.eof()) || piece_count == 0) {
    return vinput::UnexpectedError("failed to read BPE vocabulary: " + vocab_path.string());
  }
  return {};
}

constexpr bool IsSpecialControlPiece(std::string_view piece) noexcept {
  return piece == "<unk>" || piece == "<s>" || piece == "</s>" || piece == "<blk>" ||
         piece == "<sos/eos>";
}

constexpr int ParseHexNibble(char c) noexcept {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'A' && c <= 'F') {
    return 10 + (c - 'A');
  }
  if (c >= 'a' && c <= 'f') {
    return 10 + (c - 'a');
  }
  return -1;
}

constexpr std::optional<std::uint8_t> ParseByteFallbackPiece(std::string_view piece) noexcept {
  if (piece.size() != 6 || !piece.starts_with("<0x") || piece.back() != '>') {
    return std::nullopt;
  }
  const int hi = ParseHexNibble(piece[3]);
  const int lo = ParseHexNibble(piece[4]);
  if (hi < 0 || lo < 0) {
    return std::nullopt;
  }
  return static_cast<std::uint8_t>((hi << 4) | lo);
}

void AdvanceByteFallbackRun(std::string_view piece, std::size_t& next_byte,
                            bool& has_complete_table) noexcept {
  if (has_complete_table) {
    return;
  }
  const auto byte = ParseByteFallbackPiece(piece);
  if (!byte.has_value()) {
    next_byte = 0;
    return;
  }
  if (*byte == next_byte) {
    ++next_byte;
    if (next_byte == 256) {
      has_complete_table = true;
    }
  } else {
    next_byte = (*byte == 0) ? 1 : 0;
  }
}

} // namespace

vinput::Expected<void> ExportSentencePieceVocabulary(const std::filesystem::path& model_path,
                                                     const std::filesystem::path& vocab_path) {
  std::error_code size_error;
  const auto model_size = std::filesystem::file_size(model_path, size_error);
  if (size_error) {
    return vinput::UnexpectedError("failed to inspect SentencePiece model: " +
                                   size_error.message());
  }
  if (model_size > kMaxSentencePieceModelBytes) {
    return vinput::UnexpectedError("SentencePiece model exceeds 64 MiB limit: " +
                                   model_path.string());
  }

  auto mapping_res = vinput::file::MapFileReadOnly(model_path);
  if (!mapping_res) {
    return vinput::UnexpectedError("failed to open SentencePiece model: " + mapping_res.error());
  }
  const auto& mapping = *mapping_res;
  const std::string_view data = mapping.View();

  std::string output_buffer;
  output_buffer.reserve(kInitialVocabBufferSize);

  ByteReader reader(std::as_bytes(std::span(data.data(), data.size())));
  std::size_t piece_count = 0;
  while (!reader.Empty()) {
    if (auto res = HandleModelProtoField(reader, output_buffer, piece_count, model_path.string());
        !res) {
      return vinput::UnexpectedError(res.error());
    }
    if (piece_count > kMaxPieceCount || output_buffer.size() > kMaxBpeVocabularyBytes) {
      return vinput::UnexpectedError("SentencePiece vocabulary exceeds safety limits: " +
                                     model_path.string());
    }
  }

  if (piece_count == 0) {
    return vinput::UnexpectedError("SentencePiece model contains no vocabulary pieces: " +
                                   model_path.string());
  }

  if (auto res = vinput::file::AtomicWriteTextFile(vocab_path, output_buffer); !res) {
    return vinput::UnexpectedError("failed to write BPE vocabulary: " + res.error());
  }
  return {};
}

vinput::Expected<void> ValidateBpeVocabulary(const std::filesystem::path& vocab_path) {
  return ReadBpeVocabulary(vocab_path, [](std::string_view, float) {});
}

namespace vinput::asr {

namespace {

constexpr std::string_view kWordBoundary = "\xe2\x96\x81";

struct DpStep {
  float score{0.0F};
  std::size_t next{0};
  bool matched{false};
};

struct IndexRange {
  std::size_t lo{0};
  std::size_t hi{0};
};

// Narrows `[range.lo, range.hi)` (where every entry already matches `depth`
// leading bytes and has `piece.size() > depth`) to entries whose `depth`-th
// byte equals `target`. Returns an empty range when no piece shares the prefix.
IndexRange NarrowPrefixRange(std::span<const SentencePieceRecord> entries, IndexRange range,
                             std::size_t depth, unsigned char target) noexcept {
  const auto base = entries.begin();
  const auto first = std::partition_point(
      base + static_cast<std::ptrdiff_t>(range.lo), base + static_cast<std::ptrdiff_t>(range.hi),
      [depth, target](const SentencePieceRecord& rec) noexcept {
        return static_cast<unsigned char>(rec.piece[depth]) < target;
      });
  if (first == base + static_cast<std::ptrdiff_t>(range.hi) ||
      static_cast<unsigned char>(first->piece[depth]) != target) {
    return {};
  }
  const auto last =
      std::partition_point(first + 1, base + static_cast<std::ptrdiff_t>(range.hi),
                           [depth, target](const SentencePieceRecord& rec) noexcept {
                             return static_cast<unsigned char>(rec.piece[depth]) == target;
                           });
  return IndexRange{
      .lo = static_cast<std::size_t>(first - base),
      .hi = static_cast<std::size_t>(last - base),
  };
}

// Mirrors simple-sentencepiece v0.7 CalcDp at byte position `pos`: walks the
// sorted vocabulary by prefix (stopping as soon as no piece shares the prefix),
// picks the highest-scoring outgoing piece (ties keep the shorter piece), and
// falls back to score 0.0 + unmatched when no piece starts at `pos`.
DpStep BestDpStepAt(std::string_view norm, std::size_t pos,
                    std::span<const SentencePieceRecord> entries,
                    const std::vector<DpStep>& route) noexcept {
  float max_score = -std::numeric_limits<float>::infinity();
  std::size_t best_next = 0;
  bool matched = false;

  IndexRange range{.lo = 0, .hi = entries.size()};
  for (std::size_t depth = 0; range.lo < range.hi && pos + depth < norm.size(); ++depth) {
    const auto target = static_cast<unsigned char>(norm[pos + depth]);
    range = NarrowPrefixRange(entries, range, depth, target);
    if (range.lo == range.hi) {
      break;
    }
    const std::size_t len = depth + 1;
    if (entries[range.lo].piece.size() == len) {
      const float candidate = entries[range.lo].score + route[pos + len].score;
      if (!matched || candidate > max_score) {
        max_score = candidate;
        best_next = pos + len;
        matched = true;
      }
      ++range.lo;
    }
  }

  if (!matched) {
    return DpStep{.score = 0.0F, .next = 0, .matched = false};
  }
  return DpStep{.score = max_score, .next = best_next, .matched = true};
}

} // namespace

bool BpeVocabIndex::CanSegmentWord(std::string_view word) const {
  if (word.empty() || has_byte_fallback) {
    return true;
  }
  if (entries.empty()) {
    return false;
  }

  std::string norm;
  norm.reserve(kWordBoundary.size() + word.size());
  norm.append(kWordBoundary);
  norm.append(word);

  const std::string_view norm_view(norm);
  std::vector<DpStep> route(norm.size() + 1);
  route[norm.size()] = DpStep{.score = 0.0F, .next = norm.size(), .matched = true};
  for (std::size_t pos = norm.size(); pos-- > 0;) {
    route[pos] = BestDpStepAt(norm_view, pos, entries, route);
  }

  std::size_t pos = 0;
  while (pos < norm.size()) {
    if (!route[pos].matched || route[pos].next <= pos) {
      return false;
    }
    pos = route[pos].next;
  }
  return true;
}

bool BpeVocabIndex::ContainsPiece(std::string_view piece) const noexcept {
  const auto it =
      std::lower_bound(entries.begin(), entries.end(), piece,
                       [](const SentencePieceRecord& rec, std::string_view target) noexcept {
                         return std::string_view(rec.piece) < target;
                       });
  return it != entries.end() && it->piece == piece;
}

bool BpeVocabIndex::IsWordBoundaryOnlyChar(std::string_view utf8_char) const noexcept {
  if (utf8_char.empty() || utf8_char.size() > 4 || ContainsPiece(utf8_char)) {
    return false;
  }
  std::array<char, kWordBoundary.size() + 4> buf{};
  std::memcpy(buf.data(), kWordBoundary.data(), kWordBoundary.size());
  std::memcpy(buf.data() + kWordBoundary.size(), utf8_char.data(), utf8_char.size());
  return ContainsPiece(std::string_view(buf.data(), kWordBoundary.size() + utf8_char.size()));
}

Expected<BpeVocabIndex> LoadBpeVocabIndex(const std::filesystem::path& vocab_path) {
  BpeVocabIndex index;
  std::size_t next_byte = 0;
  auto res =
      ReadBpeVocabulary(vocab_path, [&index, &next_byte](std::string_view piece, float score) {
        AdvanceByteFallbackRun(piece, next_byte, index.has_byte_fallback);
        if (IsSpecialControlPiece(piece)) {
          return;
        }
        index.entries.push_back(SentencePieceRecord{.piece = std::string(piece), .score = score});
      });
  if (!res) {
    return UnexpectedError(res.error());
  }
  std::stable_sort(index.entries.begin(), index.entries.end(),
                   [](const SentencePieceRecord& lhs, const SentencePieceRecord& rhs) noexcept {
                     return std::string_view(lhs.piece) < std::string_view(rhs.piece);
                   });
  index.entries.erase(
      std::unique(index.entries.begin(), index.entries.end(),
                  [](const SentencePieceRecord& lhs, const SentencePieceRecord& rhs) noexcept {
                    return lhs.piece == rhs.piece;
                  }),
      index.entries.end());
  return index;
}

} // namespace vinput::asr
