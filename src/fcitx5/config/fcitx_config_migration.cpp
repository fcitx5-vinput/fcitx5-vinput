#include "fcitx5/config/fcitx_config_migration.h"

#include <cstdint>
#include <fcitx-config/iniparser.h>
#include <fcitx-config/rawconfig.h>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "common/config/config_migration.h"
#include "common/utils/file_utils.h"

namespace vinput::addon {

namespace {

using vinput::migration::AddonConfMigrationStatus;
using vinput::migration::MigrationChange;
using vinput::migration::MigrationReport;

enum class IniActionType : std::uint8_t {
  ReplaceKey,
  RemoveKey,
};

struct IniMigrationRule {
  IniActionType action;
  std::string_view path;
  std::string_view new_key;
};

const std::vector<IniMigrationRule>& GetIniRules() {
  static const std::vector<IniMigrationRule> kRules = {
      // v2.3.15: Consolidate legacy menu keys into MenuKey
      {IniActionType::ReplaceKey, "SceneMenuKey", "MenuKey"},
      {IniActionType::RemoveKey, "AsrMenuKey", {}},

      // v2.4.0: Remove obsolete HoldActivationDelay from addon conf
      {IniActionType::RemoveKey, "HoldActivationDelay", {}},
  };
  return kRules;
}

bool HasOutdatedIniKeys(const fcitx::RawConfig& conf) {
  const auto& rules = GetIniRules();
  bool found = false;
  conf.visitSubItems(
      [&](const fcitx::RawConfig& node, const std::string& path) {
        for (const auto& rule : rules) {
          const bool has_slash = (rule.path.find('/') != std::string_view::npos);
          if ((has_slash && path == rule.path) || (!has_slash && node.name() == rule.path)) {
            found = true;
            return false;
          }
        }
        return true;
      },
      "", true);
  return found;
}

std::vector<std::string> CollectMatchingIniPaths(const fcitx::RawConfig& root,
                                                 std::string_view target_path) {
  std::vector<std::string> matching_paths;
  const bool has_slash = (target_path.find('/') != std::string_view::npos);
  root.visitSubItems(
      [&](const fcitx::RawConfig& node, const std::string& path) {
        if (has_slash) {
          if (path == target_path) {
            matching_paths.push_back(path);
          }
        } else if (node.name() == target_path) {
          matching_paths.push_back(path);
        }
        return true;
      },
      "", true);
  return matching_paths;
}

std::pair<fcitx::RawConfig*, std::string> ResolveIniParentAndKey(fcitx::RawConfig& root,
                                                                 std::string_view path) {
  const auto slash = path.rfind('/');
  if (slash == std::string_view::npos) {
    return {&root, std::string(path)};
  }
  const auto parent_node = root.get(std::string(path.substr(0, slash)));
  return {parent_node != nullptr ? parent_node.get() : nullptr,
          std::string(path.substr(slash + 1))};
}

bool ApplyIniReplaceKeyAction(fcitx::RawConfig& parent, const std::string& key,
                              std::string_view rule_path, std::string_view rule_new_key,
                              std::vector<MigrationChange>& changes) {
  const auto old_node = parent.get(key);
  if (old_node == nullptr) {
    return false;
  }
  const std::string new_key(rule_new_key);
  if (parent.get(new_key) == nullptr) {
    auto new_node = parent.get(new_key, true);
    *new_node = *old_node;
    changes.push_back({
        .file = "vinput.conf",
        .description = "replaced key '" + std::string(rule_path) + "' with '" + new_key + "'",
    });
  } else {
    changes.push_back({
        .file = "vinput.conf",
        .description = "removed obsolete duplicate key '" + std::string(rule_path) + "'",
    });
  }
  parent.remove(key);
  return true;
}

bool ApplyIniRemoveKeyAction(fcitx::RawConfig& parent, const std::string& key,
                             std::string_view rule_path, std::vector<MigrationChange>& changes) {
  if (parent.remove(key)) {
    changes.push_back({
        .file = "vinput.conf",
        .description = "removed obsolete key '" + std::string(rule_path) + "'",
    });
    return true;
  }
  return false;
}

bool ApplySingleIniRule(fcitx::RawConfig& parent, const std::string& key,
                        const IniMigrationRule& rule, std::vector<MigrationChange>& changes) {
  switch (rule.action) {
  case IniActionType::ReplaceKey:
    return ApplyIniReplaceKeyAction(parent, key, rule.path, rule.new_key, changes);
  case IniActionType::RemoveKey:
    return ApplyIniRemoveKeyAction(parent, key, rule.path, changes);
  }
  return false;
}

bool ApplyIniRule(fcitx::RawConfig& root, const IniMigrationRule& rule,
                  std::vector<MigrationChange>& changes) {
  const auto matching_paths = CollectMatchingIniPaths(root, rule.path);
  if (matching_paths.empty()) {
    return false;
  }

  bool changed = false;
  for (const auto& path : matching_paths) {
    auto [parent, key] = ResolveIniParentAndKey(root, path);
    if (parent != nullptr && ApplySingleIniRule(*parent, key, rule, changes)) {
      changed = true;
    }
  }
  return changed;
}

bool MigrateIniConfig(fcitx::RawConfig& conf_raw, std::vector<MigrationChange>& changes) {
  bool conf_changed = false;
  for (const auto& rule : GetIniRules()) {
    if (ApplyIniRule(conf_raw, rule, changes)) {
      conf_changed = true;
    }
  }
  return conf_changed;
}

bool SaveMigratedConf(const std::filesystem::path& real_conf_path, std::string_view raw_conf,
                      fcitx::RawConfig& conf_raw_config, std::string_view timestamp,
                      MigrationReport& report) {
  auto backup_res = vinput::migration::CreateBackupFile(real_conf_path, raw_conf, timestamp);
  if (!backup_res) {
    report.error = backup_res.error();
    return false;
  }
  report.conf_backup = *backup_res;

  if (!fcitx::safeSaveAsIni(conf_raw_config, real_conf_path.string())) {
    report.error = "Failed to write migrated " + real_conf_path.string();
    return false;
  }
  return true;
}

} // namespace

AddonConfMigrationStatus MigrateFcitxAddonConfig(bool dry_run,
                                                 const std::filesystem::path& conf_path,
                                                 std::string_view timestamp,
                                                 MigrationReport& report) {
  std::filesystem::path real_conf_path;
  if (!vinput::file::ResolveSymlinkPath(conf_path, &real_conf_path, &report.error)) {
    return AddonConfMigrationStatus::Error;
  }

  std::error_code ec;
  if (!std::filesystem::is_regular_file(real_conf_path, ec)) {
    return AddonConfMigrationStatus::Unchanged;
  }

  auto read_res = vinput::file::ReadTextFile(real_conf_path);
  if (!read_res) {
    report.error = read_res.error();
    return AddonConfMigrationStatus::Error;
  }

  fcitx::RawConfig conf_raw_config;
  fcitx::readAsIni(conf_raw_config, real_conf_path.string());
  if (!HasOutdatedIniKeys(conf_raw_config)) {
    return AddonConfMigrationStatus::Unchanged;
  }

  const bool conf_changed = MigrateIniConfig(conf_raw_config, report.changes);
  if (!conf_changed) {
    return AddonConfMigrationStatus::Unchanged;
  }
  if (dry_run) {
    return AddonConfMigrationStatus::Needed;
  }

  if (!SaveMigratedConf(real_conf_path, *read_res, conf_raw_config, timestamp, report)) {
    return AddonConfMigrationStatus::Error;
  }
  return AddonConfMigrationStatus::Applied;
}

} // namespace vinput::addon
