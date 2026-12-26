#pragma once

#include <windows.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "core/version.h"

namespace cw::platform {

struct UpdateCheckOutcome {
  enum class Status { success, invalid_url, network_error, http_error, parse_error };
  Status status = Status::network_error;
  core::ReleaseInfo release;
  std::wstring detail;  ///< 失败原因或 HTTP 状态说明（可展示给用户 / 写日志）
};

/// 后台检查 GitHub Releases（latest）。WinHTTP 请求不阻塞 UI 线程；
/// 完成后向 notify_window 投递 notify_message，由 UI 调 take_outcome() 取结果。
class UpdateClient {
 public:
  UpdateClient() = default;
  ~UpdateClient();
  UpdateClient(const UpdateClient&) = delete;
  UpdateClient& operator=(const UpdateClient&) = delete;

  void check_async(HWND notify_window, UINT notify_message, std::wstring endpoint);
  [[nodiscard]] bool busy() const noexcept;
  [[nodiscard]] std::optional<UpdateCheckOutcome> take_outcome();

 private:
  struct SharedState {
    std::mutex mutex;
    std::optional<UpdateCheckOutcome> outcome;
    std::atomic<bool> busy{false};
  };

  std::shared_ptr<SharedState> state_ = std::make_shared<SharedState>();
  std::jthread worker_;
};

}  // namespace cw::platform
