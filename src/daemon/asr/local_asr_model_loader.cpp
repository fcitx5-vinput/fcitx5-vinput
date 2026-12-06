#include "daemon/asr/local_asr_model_loader.h"

#include <fmt/printf.h>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "common/asr/model_manager.h"
#include "common/config/core_config_types.h"
#include "common/config/core_config_view.h"
#include "common/i18n.h"
#include "common/notify/notification_bridge.h"
#include "common/registry/registry_i18n.h"
#include "common/utils/debug_log.h"
#include "common/utils/expected.h"

namespace vinput::daemon::asr {

vinput::Expected<LocalAsrModelContext> LoadLocalAsrModelContext(const CoreConfig& /*config*/,
                                                                const LocalAsrProvider& provider) {
  if (provider.model.empty()) {
    return vinput::UnexpectedError(
        fmt::sprintf(_("Local ASR model configuration is missing for provider '%s'."),
                     vinput::registry::LoadCachedTitle(provider.id)));
  }

  const ModelManager model_mgr(CoreConfigView::ModelBaseDir().string(), provider.model);
  if (auto ensure_result = model_mgr.EnsureModels(); !ensure_result) {
    std::string message = fmt::sprintf(_("Local ASR model check failed for provider '%s'."),
                                       vinput::registry::LoadCachedTitle(provider.id));
    message += "\n";
    message += std::move(ensure_result).error();
    return vinput::UnexpectedError(std::move(message));
  }

  auto model_info = model_mgr.GetModelInfo();
  if (!model_info) {
    return vinput::UnexpectedError("Failed to read local ASR model metadata for provider '" +
                                   vinput::registry::LoadCachedTitle(provider.id) +
                                   "': " + std::move(model_info).error());
  }

  LocalAsrModelContext context;
  context.asr_config.language = model_info->RuntimeLanguageHint();
  context.asr_config.hotwords_file = provider.hotwordsFile;
  context.info = std::move(*model_info);
  return context;
}

void NotifyLocalAsrWarnings(std::string_view provider_id, std::span<const std::string> warnings,
                            vinput::notify::NotificationBridge* notification_bridge) {
  if (warnings.empty()) {
    return;
  }
  const std::string title =
      provider_id.empty() ? std::string{} : vinput::registry::LoadCachedTitle(provider_id);
  for (const std::string& warning : warnings) {
    VLOG_WARN("{}", warning);
    if (notification_bridge != nullptr) {
      notification_bridge->DeliverNotification(
          provider_id, vinput::notify::Notification{
                           .title = title,
                           .body = warning,
                           .level = vinput::notify::NotificationLevel::Warning,
                           .is_structured = true,
                       });
    }
  }
}

} // namespace vinput::daemon::asr
