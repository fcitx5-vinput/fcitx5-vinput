#include <CLI/CLI.hpp>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdlib.h>
#include <string>
#include <vector>

#include "common/registry/registry_i18n.h"
#include "common/registry/registry_models.h"
#include "common/registry/registry_scripts.h"
#include "common/utils/file_utils.h"
#include "common/utils/sandbox.h"
#include "common/utils/scope_guard.h"

#include "cli/action.h"
#include "cli/config/register.h"
#include "cli/control/register.h"
#include "cli/runtime/systemd_client.h"
#include "cli/utils/resource_utils.h"

namespace {

void AssertTrue(bool condition, const char* message, const char* file, int line) {
  if (!condition) {
    std::cerr << "Assertion failed: " << message << " at " << file << ":" << line << "\n";
    std::abort();
  }
}

#define TEST_ASSERT(cond) AssertTrue((cond), #cond, __FILE__, __LINE__)

struct CliParseResult {
  bool success{false};
  bool has_action{false};
  std::string error_message;
};

CliParseResult ParseArgs(const std::vector<std::string>& args) {
  CLI::App app{"vinput test"};
  app.require_subcommand(0, 1);
  bool json_output = false;
  app.add_flag("-j,--json", json_output);

  vinput::cli::CliAction action;
  vinput::cli::config::RegisterConfigCli(app, &action);
  vinput::cli::control::RegisterControlCli(app, &action);

  std::vector<const char*> c_args;
  c_args.reserve(args.size() + 1);
  c_args.push_back("vinput");
  for (const auto& a : args) {
    c_args.push_back(a.c_str());
  }

  CliParseResult res;
  try {
    app.parse(static_cast<int>(c_args.size()), c_args.data());
    res.success = true;
    res.has_action = static_cast<bool>(action);
  } catch (const CLI::ParseError& e) {
    res.success = false;
    res.error_message = e.what();
  }
  return res;
}

void TestDaemonSubcommandsAndAliases() {
  TEST_ASSERT(ParseArgs({"daemon", "status"}).success);
  TEST_ASSERT(ParseArgs({"daemon", "status"}).has_action);
  TEST_ASSERT(ParseArgs({"d", "st"}).success);
  TEST_ASSERT(ParseArgs({"d", "st"}).has_action);
  TEST_ASSERT(ParseArgs({"daemon", "st"}).success);
  TEST_ASSERT(ParseArgs({"d", "status"}).success);

  TEST_ASSERT(ParseArgs({"daemon", "start"}).success);
  TEST_ASSERT(ParseArgs({"d", "stop"}).success);
  TEST_ASSERT(ParseArgs({"d", "restart"}).success);

  TEST_ASSERT(ParseArgs({"d", "log", "-f", "-n", "50", "-l", "warn"}).success);
  TEST_ASSERT(ParseArgs({"daemon", "pipe", "--ime", "-s", "default"}).success);
  TEST_ASSERT(ParseArgs({"d", "pipe"}).success);

  // 'logs' alias is forbidden and must fail
  TEST_ASSERT(!ParseArgs({"d", "logs"}).success);
  TEST_ASSERT(!ParseArgs({"daemon", "logs"}).success);
}

void TestRecordingSubcommandsAndAliases() {
  TEST_ASSERT(ParseArgs({"recording", "start"}).success);
  TEST_ASSERT(ParseArgs({"recording", "start"}).has_action);
  TEST_ASSERT(ParseArgs({"rec", "start"}).success);
  TEST_ASSERT(ParseArgs({"rec", "start"}).has_action);
  TEST_ASSERT(ParseArgs({"rec", "stop", "-s", "default"}).success);
  TEST_ASSERT(ParseArgs({"rec", "toggle"}).success);
}

void TestConfigSubcommandsAndAliases() {
  TEST_ASSERT(ParseArgs({"config", "init"}).success);
  TEST_ASSERT(ParseArgs({"config", "init", "-f"}).success);
  TEST_ASSERT(ParseArgs({"cfg", "init"}).success);
  TEST_ASSERT(ParseArgs({"cfg", "get", "/global/capture_device"}).success);

  // Top-level init is removed
  TEST_ASSERT(!ParseArgs({"init"}).success);
}

void TestDeviceSubcommandsAndAliases() {
  TEST_ASSERT(ParseArgs({"device", "list"}).success);
  TEST_ASSERT(ParseArgs({"dev", "ls"}).success);
  TEST_ASSERT(ParseArgs({"dev", "use", "default"}).success);
}

void TestProviderSubcommandsAndAliases() {
  TEST_ASSERT(ParseArgs({"provider", "list"}).success);
  TEST_ASSERT(ParseArgs({"prov", "ls", "-a"}).success);
  TEST_ASSERT(ParseArgs({"prov", "use", "test-prov"}).success);
}

void TestAdapterSubcommandsAndAliases() {
  TEST_ASSERT(ParseArgs({"adapter", "list"}).success);
  TEST_ASSERT(ParseArgs({"adapter", "ls", "-a"}).success);
  TEST_ASSERT(ParseArgs({"adapter", "add", "test-adapter", "-e", "K=V"}).success);
  TEST_ASSERT(ParseArgs({"adapter", "update", "test-adapter", "-f"}).success);
  TEST_ASSERT(ParseArgs({"adapter", "up", "-a"}).success);
  TEST_ASSERT(ParseArgs({"adapter", "edit", "test-adapter"}).success);
  TEST_ASSERT(ParseArgs({"adapter", "e", "test-adapter"}).success);
  TEST_ASSERT(ParseArgs({"adapter", "remove", "test-adapter"}).success);
  TEST_ASSERT(ParseArgs({"adapter", "rm", "test-adapter"}).success);
}

void TestTriggerSubcommandsAndAliases() {
  TEST_ASSERT(ParseArgs({"trigger", "list"}).success);
  TEST_ASSERT(ParseArgs({"trigger", "list", "-a"}).success);
  TEST_ASSERT(ParseArgs({"trig", "ls"}).success);
  TEST_ASSERT(ParseArgs({"trig", "ls", "--available"}).success);

  TEST_ASSERT(ParseArgs({"trigger", "add", "hotkey"}).success);
  TEST_ASSERT(ParseArgs({"trig", "add", "hotkey", "-e", "KEY=val"}).success);
  TEST_ASSERT(ParseArgs({"trig", "add", "hotkey", "--env", "K1=V1", "-e", "K2=V2"}).success);
  TEST_ASSERT(!ParseArgs({"trigger", "add"}).success);

  TEST_ASSERT(ParseArgs({"trigger", "update", "hotkey"}).success);
  TEST_ASSERT(ParseArgs({"trigger", "update", "-a"}).success);
  TEST_ASSERT(ParseArgs({"trigger", "update", "--all"}).success);
  TEST_ASSERT(ParseArgs({"trig", "up", "hotkey", "-f"}).success);
  TEST_ASSERT(ParseArgs({"trig", "up", "-a", "--force"}).success);

  TEST_ASSERT(ParseArgs({"trigger", "edit", "hotkey"}).success);
  TEST_ASSERT(ParseArgs({"trig", "e", "hotkey"}).success);
  TEST_ASSERT(!ParseArgs({"trigger", "edit"}).success);

  TEST_ASSERT(ParseArgs({"trigger", "remove", "hotkey"}).success);
  TEST_ASSERT(ParseArgs({"trig", "rm", "hotkey"}).success);
  TEST_ASSERT(!ParseArgs({"trigger", "remove"}).success);

  TEST_ASSERT(ParseArgs({"trig", "start", "hotkey"}).success);
  TEST_ASSERT(ParseArgs({"trig", "stop", "hotkey"}).success);
}

void TestReceiverSubcommandsAndAliases() {
  TEST_ASSERT(ParseArgs({"receiver", "list"}).success);
  TEST_ASSERT(ParseArgs({"receiver", "list", "-a"}).success);
  TEST_ASSERT(ParseArgs({"recv", "ls"}).success);
  TEST_ASSERT(ParseArgs({"recv", "ls", "--available"}).success);

  TEST_ASSERT(ParseArgs({"receiver", "add", "fcitx"}).success);
  TEST_ASSERT(ParseArgs({"recv", "add", "fcitx", "-e", "KEY=val"}).success);
  TEST_ASSERT(ParseArgs({"recv", "add", "fcitx", "--env", "K1=V1", "-e", "K2=V2"}).success);
  TEST_ASSERT(!ParseArgs({"receiver", "add"}).success);

  TEST_ASSERT(ParseArgs({"receiver", "update", "fcitx"}).success);
  TEST_ASSERT(ParseArgs({"receiver", "update", "-a"}).success);
  TEST_ASSERT(ParseArgs({"receiver", "update", "--all"}).success);
  TEST_ASSERT(ParseArgs({"recv", "up", "fcitx", "-f"}).success);
  TEST_ASSERT(ParseArgs({"recv", "up", "-a", "--force"}).success);

  TEST_ASSERT(ParseArgs({"receiver", "edit", "fcitx"}).success);
  TEST_ASSERT(ParseArgs({"recv", "e", "fcitx"}).success);
  TEST_ASSERT(!ParseArgs({"receiver", "edit"}).success);

  TEST_ASSERT(ParseArgs({"receiver", "remove", "fcitx"}).success);
  TEST_ASSERT(ParseArgs({"recv", "rm", "fcitx"}).success);
  TEST_ASSERT(!ParseArgs({"receiver", "remove"}).success);

  TEST_ASSERT(ParseArgs({"recv", "start", "fcitx"}).success);
  TEST_ASSERT(ParseArgs({"recv", "stop", "fcitx"}).success);
}

void TestListenRemoved() {
  // Top-level listen was removed and subsumed by daemon pipe
  TEST_ASSERT(!ParseArgs({"listen"}).success);
}

void TestJournalctlLogsDisablesPager() {
  if (vinput::sandbox::IsInSandbox()) {
    return;
  }
  namespace fs = std::filesystem;
  const auto temp_dir = vinput::file::ScopedTempDir::Create();
  TEST_ASSERT(temp_dir != nullptr);

  const fs::path args_file = temp_dir->Path() / "captured_args.txt";
  const fs::path stub_journalctl = temp_dir->Path() / "journalctl";
  const std::string script = "#!/bin/sh\n"
                             "printf '%s\\n' \"$*\" > \"" +
                             args_file.string() +
                             "\"\n"
                             "printf '%s\\n' \"$*\"\n";
  TEST_ASSERT(vinput::file::AtomicWriteTextFile(stub_journalctl, script).has_value());
  fs::permissions(stub_journalctl, fs::perms::owner_all | fs::perms::group_read |
                                       fs::perms::group_exec | fs::perms::others_read |
                                       fs::perms::others_exec);

  const char* prev_path_raw = std::getenv("PATH");
  const std::string prev_path = prev_path_raw != nullptr ? prev_path_raw : "";
  const bool had_path = prev_path_raw != nullptr;
  const auto restore_path = vinput::MakeScopeExit([&]() {
    if (had_path) {
      ::setenv("PATH", prev_path.c_str(), 1);
    } else {
      ::unsetenv("PATH");
    }
  });
  const std::string test_path =
      prev_path.empty() ? temp_dir->Path().string() : temp_dir->Path().string() + ":" + prev_path;
  TEST_ASSERT(::setenv("PATH", test_path.c_str(), 1) == 0);

  const std::string text = vinput::cli::JournalctlLogsText(42);
  TEST_ASSERT(text.find("--no-pager") != std::string::npos);
  TEST_ASSERT(text.find("-n 42") != std::string::npos);

  TEST_ASSERT(vinput::cli::JournalctlLogs(true, 50, "warn") == 0);
  const auto recorded = vinput::file::ReadTextFile(args_file);
  TEST_ASSERT(recorded.has_value());
  TEST_ASSERT(recorded->find("--no-pager") != std::string::npos);
  TEST_ASSERT(recorded->find("-f") != std::string::npos);
  TEST_ASSERT(recorded->find("-p warning") != std::string::npos);
}

void TestDisplayMapsMergeLocalOnlyI18nEntries() {
  const vinput::registry::I18nMap i18n_map = {
      {"provider.remote.demo.title", "Remote Demo"},
      {"provider.remote.demo.description", "Remote desc"},
      {"provider.local.custom.title", "Local Custom"},
      {"provider.local.custom.description", "Local desc"},
      {"model.local.custom.title", "Local Model"},
      {"model.local.custom.description", "Local model desc"},
  };

  vinput::script::RegistryEntry remote_entry;
  remote_entry.id = "provider.remote.demo";
  remote_entry.short_id = "demo";
  remote_entry.readme_url = "https://example.com/demo";

  const auto script_map = vinput::cli::BuildScriptDisplayMap({remote_entry}, i18n_map);
  const auto remote_it = script_map.find("provider.remote.demo");
  TEST_ASSERT(remote_it != script_map.end());
  TEST_ASSERT(remote_it->second.short_id == "demo");
  TEST_ASSERT(remote_it->second.title == "Remote Demo");
  TEST_ASSERT(remote_it->second.readme_url == "https://example.com/demo");

  const auto local_it = script_map.find("provider.local.custom");
  TEST_ASSERT(local_it != script_map.end());
  TEST_ASSERT(local_it->second.title == "Local Custom");
  TEST_ASSERT(local_it->second.description == "Local desc");
  TEST_ASSERT(vinput::cli::HumanizeResourceId(script_map, "provider.local.custom") ==
              "provider.local.custom");

  const auto model_map = vinput::cli::BuildModelDisplayMap({}, i18n_map);
  const auto model_it = model_map.find("model.local.custom");
  TEST_ASSERT(model_it != model_map.end());
  TEST_ASSERT(model_it->second.title == "Local Model");
  TEST_ASSERT(model_it->second.description == "Local model desc");
}

} // namespace

int main() {
  TestDaemonSubcommandsAndAliases();
  TestRecordingSubcommandsAndAliases();
  TestConfigSubcommandsAndAliases();
  TestDeviceSubcommandsAndAliases();
  TestProviderSubcommandsAndAliases();
  TestAdapterSubcommandsAndAliases();
  TestTriggerSubcommandsAndAliases();
  TestReceiverSubcommandsAndAliases();
  TestListenRemoved();
  TestJournalctlLogsDisablesPager();
  TestDisplayMapsMergeLocalOnlyI18nEntries();
  std::cout << "All CLI command tests passed successfully.\n";
  return 0;
}
