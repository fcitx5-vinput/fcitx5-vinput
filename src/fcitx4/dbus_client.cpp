#include "fcitx4/dbus_client.h"

#include <cstring>
#include <utility>

#include "common/runtime/runtime_defaults.h"

namespace vinput::fcitx4 {

namespace {

constexpr std::uint64_t kDbusTimeoutUsec =
    static_cast<std::uint64_t>(vinput::runtime::kDbusCallTimeoutMs) * 1000ULL;

std::string ReadSingleString(sd_bus_message* m) {
  const char* text = nullptr;
  if (!m || sd_bus_message_read(m, "s", &text) < 0 || !text) {
    return {};
  }
  return std::string(text);
}

std::string ExtractBusError(sd_bus_message* m) {
  if (!m) {
    return "D-Bus call failed";
  }
  const sd_bus_error* err = sd_bus_message_get_error(m);
  if (err && err->message) {
    return std::string(err->message);
  }
  if (err && err->name) {
    return std::string(err->name);
  }
  return "D-Bus call failed";
}

} // namespace

DbusClient::DbusClient(DaemonCallbacks callbacks) : callbacks_(std::move(callbacks)) {}

DbusClient::~DbusClient() {
  Disconnect();
}

bool DbusClient::Connect() {
  if (bus_) {
    return true;
  }

  int ret = sd_bus_open_user(&bus_);
  if (ret < 0 || !bus_) {
    bus_ = nullptr;
    ReportError(std::strerror(-ret));
    return false;
  }

  const int r1 = sd_bus_match_signal(bus_, &status_signal_slot_, vinput::dbus::kBusName,
                                     vinput::dbus::kObjectPath, vinput::dbus::kInterface,
                                     vinput::dbus::kSignalStatusChanged,
                                     &DbusClient::OnStatusChangedSignal, this);
  const int r2 = sd_bus_match_signal(bus_, &partial_signal_slot_, vinput::dbus::kBusName,
                                     vinput::dbus::kObjectPath, vinput::dbus::kInterface,
                                     vinput::dbus::kSignalRecognitionPartial,
                                     &DbusClient::OnRecognitionPartialSignal, this);
  const int r3 = sd_bus_match_signal(bus_, &result_signal_slot_, vinput::dbus::kBusName,
                                     vinput::dbus::kObjectPath, vinput::dbus::kInterface,
                                     vinput::dbus::kSignalRecognitionResult,
                                     &DbusClient::OnRecognitionResultSignal, this);
  if (r1 < 0 || r2 < 0 || r3 < 0) {
    Disconnect();
    ReportError("Failed to subscribe to vinput-daemon D-Bus signals");
    return false;
  }
  return true;
}

void DbusClient::Disconnect() {
  ResetActionSlot();
  ResetStatusSlot();
  if (status_signal_slot_) {
    sd_bus_slot_unref(status_signal_slot_);
    status_signal_slot_ = nullptr;
  }
  if (partial_signal_slot_) {
    sd_bus_slot_unref(partial_signal_slot_);
    partial_signal_slot_ = nullptr;
  }
  if (result_signal_slot_) {
    sd_bus_slot_unref(result_signal_slot_);
    result_signal_slot_ = nullptr;
  }
  if (bus_) {
    sd_bus_flush_close_unref(bus_);
    bus_ = nullptr;
  }
}

int DbusClient::GetFd() const {
  return bus_ ? sd_bus_get_fd(bus_) : -1;
}

int DbusClient::GetEvents() const {
  return bus_ ? sd_bus_get_events(bus_) : 0;
}

void DbusClient::ProcessEvents() {
  if (!bus_) {
    return;
  }
  while (sd_bus_process(bus_, nullptr) > 0) {
  }
}

void DbusClient::ResetActionSlot() {
  if (action_call_slot_) {
    sd_bus_slot_unref(action_call_slot_);
    action_call_slot_ = nullptr;
  }
}

void DbusClient::ResetStatusSlot() {
  if (status_call_slot_) {
    sd_bus_slot_unref(status_call_slot_);
    status_call_slot_ = nullptr;
  }
}

void DbusClient::SendActionCall(const char* method_name,
                                const std::function<int(sd_bus_message*)>& append_args) {
  ++status_epoch_;
  if (!Connect()) {
    return;
  }
  ResetActionSlot();
  sd_bus_message* msg = nullptr;
  int ret =
      sd_bus_message_new_method_call(bus_, &msg, vinput::dbus::kBusName, vinput::dbus::kObjectPath,
                                     vinput::dbus::kInterface, method_name);
  if (ret >= 0 && append_args) {
    ret = append_args(msg);
  }
  if (ret >= 0) {
    ret = sd_bus_call_async(bus_, &action_call_slot_, msg, &DbusClient::OnAsyncCallReply, this,
                            kDbusTimeoutUsec);
  }
  if (msg) {
    sd_bus_message_unref(msg);
  }
  if (ret < 0) {
    ReportError(std::strerror(-ret));
  }
}

void DbusClient::StartRecording() {
  SendActionCall(vinput::dbus::kMethodStartRecording, nullptr);
}

void DbusClient::StartCommandRecording(const std::string& selected_text) {
  SendActionCall(vinput::dbus::kMethodStartCommandRecording, [&](sd_bus_message* msg) {
    return sd_bus_message_append(msg, "s", selected_text.c_str());
  });
}

void DbusClient::StopRecording(const std::string& scene_id) {
  SendActionCall(vinput::dbus::kMethodStopRecording, [&](sd_bus_message* msg) {
    return sd_bus_message_append(msg, "s", scene_id.c_str());
  });
}

void DbusClient::CancelOperation(bool commit_raw_text) {
  SendActionCall(vinput::dbus::kMethodCancelOperation, [&](sd_bus_message* msg) {
    return sd_bus_message_append(msg, "b", commit_raw_text ? 1 : 0);
  });
}

void DbusClient::QueryStatus() {
  pending_status_query_epoch_ = status_epoch_;
  if (!Connect()) {
    return;
  }
  ResetStatusSlot();
  sd_bus_message* msg = nullptr;
  int ret =
      sd_bus_message_new_method_call(bus_, &msg, vinput::dbus::kBusName, vinput::dbus::kObjectPath,
                                     vinput::dbus::kInterface, vinput::dbus::kMethodGetStatus);
  if (ret < 0) {
    ReportError(std::strerror(-ret));
    return;
  }
  ret = sd_bus_call_async(bus_, &status_call_slot_, msg, &DbusClient::OnGetStatusReply, this,
                          kDbusTimeoutUsec);
  sd_bus_message_unref(msg);
  if (ret < 0) {
    ReportError(std::strerror(-ret));
  }
}

int DbusClient::OnStatusChangedSignal(sd_bus_message* m, void* userdata,
                                      sd_bus_error* /*ret_error*/) {
  auto* self = static_cast<DbusClient*>(userdata);
  if (!self) {
    return 0;
  }
  ++self->status_epoch_;
  if (self->callbacks_.on_status_changed) {
    self->callbacks_.on_status_changed(vinput::dbus::StringToStatus(ReadSingleString(m)));
  }
  return 0;
}

int DbusClient::OnRecognitionPartialSignal(sd_bus_message* m, void* userdata,
                                           sd_bus_error* /*ret_error*/) {
  auto* self = static_cast<DbusClient*>(userdata);
  if (self && self->callbacks_.on_recognition_partial) {
    self->callbacks_.on_recognition_partial(ReadSingleString(m));
  }
  return 0;
}

int DbusClient::OnRecognitionResultSignal(sd_bus_message* m, void* userdata,
                                          sd_bus_error* /*ret_error*/) {
  auto* self = static_cast<DbusClient*>(userdata);
  if (self && self->callbacks_.on_recognition_result) {
    self->callbacks_.on_recognition_result(ReadSingleString(m));
  }
  return 0;
}

int DbusClient::OnAsyncCallReply(sd_bus_message* m, void* userdata, sd_bus_error* /*ret_error*/) {
  auto* self = static_cast<DbusClient*>(userdata);
  if (!self) {
    return 0;
  }
  self->ResetActionSlot();
  if (sd_bus_message_is_method_error(m, nullptr) > 0) {
    self->ReportError(ExtractBusError(m));
  }
  return 0;
}

int DbusClient::OnGetStatusReply(sd_bus_message* m, void* userdata, sd_bus_error* /*ret_error*/) {
  auto* self = static_cast<DbusClient*>(userdata);
  if (!self) {
    return 0;
  }
  self->ResetStatusSlot();
  if (sd_bus_message_is_method_error(m, nullptr) > 0) {
    self->ReportError(ExtractBusError(m));
    return 0;
  }
  if (self->pending_status_query_epoch_ == self->status_epoch_ &&
      self->callbacks_.on_status_changed) {
    self->callbacks_.on_status_changed(vinput::dbus::StringToStatus(ReadSingleString(m)));
  }
  return 0;
}

void DbusClient::ReportError(const std::string& message) const {
  if (callbacks_.on_error) {
    callbacks_.on_error(message);
  }
}

} // namespace vinput::fcitx4
