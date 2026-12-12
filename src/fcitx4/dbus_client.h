#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <systemd/sd-bus.h>

#include "common/dbus/dbus_interface.h"

namespace vinput::fcitx4 {

struct DaemonCallbacks {
  std::function<void(vinput::dbus::Status)> on_status_changed;
  std::function<void(const std::string&)> on_recognition_partial;
  std::function<void(const std::string&)> on_recognition_result;
  std::function<void(const std::string&)> on_error;
};

class DbusClient {
public:
  explicit DbusClient(DaemonCallbacks callbacks);
  ~DbusClient();

  DbusClient(const DbusClient&) = delete;
  DbusClient& operator=(const DbusClient&) = delete;

  bool Connect();
  void Disconnect();

  int GetFd() const;
  int GetEvents() const;
  void ProcessEvents();

  void StartRecording();
  void StartCommandRecording(const std::string& selected_text);
  void StopRecording(const std::string& scene_id = {});
  void CancelOperation(bool commit_raw_text = false);
  void QueryStatus();

private:
  static int OnStatusChangedSignal(sd_bus_message* m, void* userdata, sd_bus_error* ret_error);
  static int OnRecognitionPartialSignal(sd_bus_message* m, void* userdata, sd_bus_error* ret_error);
  static int OnRecognitionResultSignal(sd_bus_message* m, void* userdata, sd_bus_error* ret_error);
  static int OnAsyncCallReply(sd_bus_message* m, void* userdata, sd_bus_error* ret_error);
  static int OnGetStatusReply(sd_bus_message* m, void* userdata, sd_bus_error* ret_error);

  void ReportError(const std::string& message) const;
  void SendActionCall(const char* method_name,
                      const std::function<int(sd_bus_message*)>& append_args);
  void ResetActionSlot();
  void ResetStatusSlot();

  DaemonCallbacks callbacks_;
  sd_bus* bus_ = nullptr;
  sd_bus_slot* status_signal_slot_ = nullptr;
  sd_bus_slot* partial_signal_slot_ = nullptr;
  sd_bus_slot* result_signal_slot_ = nullptr;
  sd_bus_slot* action_call_slot_ = nullptr;
  sd_bus_slot* status_call_slot_ = nullptr;
  std::uint64_t status_epoch_ = 0;
  std::uint64_t pending_status_query_epoch_ = 0;
};

} // namespace vinput::fcitx4
