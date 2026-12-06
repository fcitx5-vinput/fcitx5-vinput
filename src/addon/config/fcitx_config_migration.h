#pragma once

#include <filesystem>
#include <string_view>

#include "common/config/config_migration.h"

namespace vinput::addon {

// Migrate Fcitx5's `vinput.conf` using Fcitx5's native RawConfig INI API.
vinput::migration::AddonConfMigrationStatus
MigrateFcitxAddonConfig(bool dry_run, const std::filesystem::path& conf_path,
                        std::string_view timestamp, vinput::migration::MigrationReport& report);

} // namespace vinput::addon
