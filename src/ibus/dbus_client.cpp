#include "ibus/dbus_client.h"

#include <cstring>
#include <utility>

#include "common/runtime/runtime_defaults.h"

namespace vinput::ibus {

namespace {

std::string ExtractSingleString(GVariant* parameters) {
  if (!parameters || !g_variant_is_of_type(parameters, G_VARIANT_TYPE("(s)"))) {
    return {};
  }
  const gchar* text = nullptr;
  g_variant_get(parameters, "(&s)", &text);
  return text ? std::string(text) : std::string();
}

} // namespace

DbusClient::DbusClient(DaemonCallbacks callbacks) : callbacks_(std::move(callbacks)) {}

DbusClient::~DbusClient() {
  Disconnect();
}

bool DbusClient::Connect() {
  if (connection_) {
    return true;
  }

  GError* error = nullptr;
  connection_ = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error);
  if (!connection_) {
    std::string msg = error && error->message ? error->message : "Failed to connect session bus";
    if (error) {
      g_error_free(error);
    }
    ReportError(msg);
    return false;
  }

  cancellable_ = g_cancellable_new();
  signal_sub_id_ = g_dbus_connection_signal_subscribe(
      connection_, vinput::dbus::kBusName, vinput::dbus::kInterface, nullptr,
      vinput::dbus::kObjectPath, nullptr, G_DBUS_SIGNAL_FLAGS_NONE, &DbusClient::OnSignalReceived,
      this, nullptr);
  return true;
}

void DbusClient::Disconnect() {
  if (cancellable_) {
    g_cancellable_cancel(cancellable_);
    g_object_unref(cancellable_);
    cancellable_ = nullptr;
  }
  if (connection_) {
    if (signal_sub_id_ != 0) {
      g_dbus_connection_signal_unsubscribe(connection_, signal_sub_id_);
      signal_sub_id_ = 0;
    }
    g_object_unref(connection_);
    connection_ = nullptr;
  }
}

void DbusClient::StartRecording() {
  ++status_epoch_;
  CallAsync(vinput::dbus::kMethodStartRecording, nullptr, &DbusClient::OnAsyncCallFinished);
}

void DbusClient::StartCommandRecording(const std::string& selected_text) {
  ++status_epoch_;
  CallAsync(vinput::dbus::kMethodStartCommandRecording, g_variant_new("(s)", selected_text.c_str()),
            &DbusClient::OnAsyncCallFinished);
}

void DbusClient::StopRecording(const std::string& scene_id) {
  ++status_epoch_;
  CallAsync(vinput::dbus::kMethodStopRecording, g_variant_new("(s)", scene_id.c_str()),
            &DbusClient::OnAsyncCallFinished);
}

void DbusClient::CancelOperation(bool commit_raw_text) {
  ++status_epoch_;
  CallAsync(vinput::dbus::kMethodCancelOperation,
            g_variant_new("(b)", commit_raw_text ? TRUE : FALSE), &DbusClient::OnAsyncCallFinished);
}

void DbusClient::QueryStatus() {
  pending_status_query_epoch_ = status_epoch_;
  CallAsync(vinput::dbus::kMethodGetStatus, nullptr, &DbusClient::OnGetStatusFinished);
}

void DbusClient::CallAsync(const char* method_name, GVariant* parameters,
                           GAsyncReadyCallback callback) {
  if (!Connect()) {
    if (parameters) {
      g_variant_unref(g_variant_ref_sink(parameters));
    }
    return;
  }

  g_dbus_connection_call(
      connection_, vinput::dbus::kBusName, vinput::dbus::kObjectPath, vinput::dbus::kInterface,
      method_name, parameters, nullptr, G_DBUS_CALL_FLAGS_NONE,
      static_cast<gint>(vinput::runtime::kDbusCallTimeoutMs), cancellable_, callback, this);
}

void DbusClient::OnSignalReceived(GDBusConnection* /*connection*/, const gchar* /*sender_name*/,
                                  const gchar* /*object_path*/, const gchar* /*interface_name*/,
                                  const gchar* signal_name, GVariant* parameters,
                                  gpointer user_data) {
  auto* self = static_cast<DbusClient*>(user_data);
  if (self && signal_name) {
    self->HandleSignal(signal_name, parameters);
  }
}

void DbusClient::HandleSignal(const char* signal_name, GVariant* parameters) {
  if (std::strcmp(signal_name, vinput::dbus::kSignalStatusChanged) == 0) {
    ++status_epoch_;
    if (callbacks_.on_status_changed) {
      callbacks_.on_status_changed(vinput::dbus::StringToStatus(ExtractSingleString(parameters)));
    }
    return;
  }
  if (std::strcmp(signal_name, vinput::dbus::kSignalRecognitionPartial) == 0) {
    if (callbacks_.on_recognition_partial) {
      callbacks_.on_recognition_partial(ExtractSingleString(parameters));
    }
    return;
  }
  if (std::strcmp(signal_name, vinput::dbus::kSignalRecognitionResult) == 0) {
    if (callbacks_.on_recognition_result) {
      callbacks_.on_recognition_result(ExtractSingleString(parameters));
    }
  }
}

void DbusClient::OnAsyncCallFinished(GObject* source_object, GAsyncResult* res,
                                     gpointer user_data) {
  auto* self = static_cast<DbusClient*>(user_data);
  GError* error = nullptr;
  GVariant* result = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source_object), res, &error);
  if (result) {
    g_variant_unref(result);
    return;
  }
  if (error) {
    const bool cancelled = g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED) != FALSE;
    std::string msg = error->message ? error->message : "D-Bus call failed";
    g_error_free(error);
    if (!cancelled && self) {
      self->ReportError(msg);
    }
  }
}

void DbusClient::OnGetStatusFinished(GObject* source_object, GAsyncResult* res,
                                     gpointer user_data) {
  auto* self = static_cast<DbusClient*>(user_data);
  GError* error = nullptr;
  GVariant* result = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source_object), res, &error);
  if (!result) {
    if (error) {
      const bool cancelled = g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED) != FALSE;
      std::string msg = error->message ? error->message : "GetStatus failed";
      g_error_free(error);
      if (!cancelled && self) {
        self->ReportError(msg);
      }
    }
    return;
  }

  const std::string status_str = ExtractSingleString(result);
  g_variant_unref(result);
  if (self && self->pending_status_query_epoch_ == self->status_epoch_ &&
      self->callbacks_.on_status_changed) {
    self->callbacks_.on_status_changed(vinput::dbus::StringToStatus(status_str));
  }
}

void DbusClient::ReportError(const std::string& message) const {
  if (callbacks_.on_error) {
    callbacks_.on_error(message);
  }
}

} // namespace vinput::ibus
