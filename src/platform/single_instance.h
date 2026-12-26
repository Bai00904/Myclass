#pragma once

#include "platform/win32/unique_handle.h"

namespace cw::platform {

/// 命名互斥体保证单实例。持有对象期间互斥体一直有效。
class SingleInstance {
 public:
  SingleInstance();
  ~SingleInstance() = default;
  SingleInstance(const SingleInstance&) = delete;
  SingleInstance& operator=(const SingleInstance&) = delete;

  [[nodiscard]] bool valid() const noexcept { return valid_; }
  [[nodiscard]] bool primary() const noexcept { return primary_; }

  /// 让已运行实例的设置窗口显示出来（投递进程间窗口消息）。
  [[nodiscard]] static bool signal_existing_instance();

 private:
  UniqueKernelHandle mutex_;
  bool valid_ = false;
  bool primary_ = false;
};

}  // namespace cw::platform
