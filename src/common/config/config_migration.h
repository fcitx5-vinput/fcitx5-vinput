#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <tl/expected.hpp>
#include <vector>

namespace vinput::migration {

struct MigrationChange {
  std::string file;
  std::string description;
};

struct MigrationReport {
  bool needed = false;
  // True if at least one config file was written to disk during this run (including partial
  // success when core config was written before an addon migration error).
  bool applied = false;
  std::filesystem::path config_file;
  std::filesystem::path conf_file;
  std::filesystem::path config_backup;
  std::filesystem::path conf_backup;
  std::vector<MigrationChange> changes;
  std::string error;
};

enum class AddonConfMigrationStatus : std::uint8_t {
  Unchanged,
  Needed,
  Applied,
  Error,
};

using AddonConfMigrator = AddonConfMigrationStatus (*)(bool dry_run,
                                                       const std::filesystem::path& conf_path,
                                                       std::string_view timestamp,
                                                       MigrationReport& report);

// Create a timestamped backup next to target_path under `backups/`.
tl::expected<std::filesystem::path, std::string>
CreateBackupFile(const std::filesystem::path& target_path, std::string_view raw_content,
                 std::string_view timestamp);

// Run all registered migrations in order, with automatic backups before modifying files.
// When `addon_migrator` is provided, it migrates `conf_path` (defaulting to the Fcitx5 addon
// config path) alongside `config.json`.
MigrationReport RunConfigMigration(bool dry_run = false,
                                   const std::filesystem::path& config_path = {},
                                   const std::filesystem::path& conf_path = {},
                                   AddonConfMigrator addon_migrator = nullptr);

} // namespace vinput::migration
