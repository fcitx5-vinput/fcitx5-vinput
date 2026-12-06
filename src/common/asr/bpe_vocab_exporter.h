#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>

#include "common/utils/expected.h"

namespace vinput::asr {

struct TransparentStringHash {
  using is_transparent = void;

  [[nodiscard]] std::size_t operator()(std::string_view sv) const noexcept {
    return std::hash<std::string_view>{}(sv);
  }
};

struct BpeVocabIndex {
  std::unordered_map<std::string, float, TransparentStringHash, std::equal_to<>> pieces;
  std::size_t max_piece_bytes{0};
  bool has_byte_fallback{false};

  // Returns true if simple-sentencepiece's scored DP path for `word` ("▁" + word)
  // covers the entire string without producing <unk> (or byte fallback is complete).
  [[nodiscard]] bool CanSegmentWord(std::string_view word) const;

  // Returns true if `piece` is a valid non-control vocabulary entry.
  [[nodiscard]] bool ContainsPiece(std::string_view piece) const noexcept;

  // Returns true if `utf8_char` only appears in the vocabulary with a leading "▁"
  // and has no bare form, meaning it needs a word boundary before it.
  [[nodiscard]] bool IsWordBoundaryOnlyChar(std::string_view utf8_char) const noexcept;
};

struct SentencePieceRecord {
  std::string piece;
  float score{0.0F};
};

Expected<SentencePieceRecord> ParseSentencePiece(std::span<const std::byte> message);

Expected<BpeVocabIndex> LoadBpeVocabIndex(const std::filesystem::path& vocab_path);

} // namespace vinput::asr

// Exports the piece table embedded in a SentencePiece ModelProto to the text
// vocabulary format expected by sherpa-onnx's model.bpe_vocab option.
vinput::Expected<void> ExportSentencePieceVocabulary(const std::filesystem::path& model_path,
                                                     const std::filesystem::path& vocab_path);

// Checks the tab-separated piece/score format consumed by simple-sentencepiece.
vinput::Expected<void> ValidateBpeVocabulary(const std::filesystem::path& vocab_path);
