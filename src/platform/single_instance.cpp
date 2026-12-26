#include "platform/single_instance.h"

#include <windows.h>

#include "platform/app_messages.h"

namespace cw::platform {
namespace {
constexpr wchar_t kMutexName[] = L"Local\\ClassWheel.SingleInstance.6F1B7A22-9D02-4C4A-8B6D-1D56D6E1C3B4";
}

SingleInstance::SingleInstance() {
  mutex_.reset(CreateMutexW(nullptr, FALSE, kMutexName));
  if (!mutex_) {
    valid_ = false;
    primary_ = false;
    return;
  }
  valid_ = true;
  primary_ = GetLastError() != ERROR_ALREADY_EXISTS;
}

bool SingleInstance::signal_existing_instance() {
  const HWND existing = FindWindowW(kWheelWindowClass, nullptr);
  if (existing == nullptr) {
    return false;
  }
  const UINT message = RegisterWindowMessageW(kShowSettingsMessageName);
  if (message == 0) {
    return false;
  }
  return PostMessageW(existing, message, 0, 0) != FALSE;
}

}  // namespace cw::platform
