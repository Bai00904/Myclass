#pragma once

#include <windows.h>
#include <winhttp.h>

#include <utility>

namespace cw::platform {

struct CloseKernelHandle {
  void operator()(HANDLE handle) const noexcept {
    if (handle != nullptr && handle != INVALID_HANDLE_VALUE) {
      ::CloseHandle(handle);
    }
  }
};

struct CloseRegistryKey {
  void operator()(HKEY key) const noexcept {
    if (key != nullptr) {
      ::RegCloseKey(key);
    }
  }
};

struct CloseWinHttpHandle {
  void operator()(HINTERNET handle) const noexcept {
    if (handle != nullptr) {
      ::WinHttpCloseHandle(handle);
    }
  }
};

/// Rule of Five: move-only RAII wrapper. No naked Close/Delete in call sites.
template <typename Handle, typename Traits>
class UniqueHandle {
 public:
  UniqueHandle() = default;
  explicit UniqueHandle(Handle handle) noexcept : handle_(handle) {}
  ~UniqueHandle() { reset(); }

  UniqueHandle(const UniqueHandle&) = delete;
  UniqueHandle& operator=(const UniqueHandle&) = delete;

  UniqueHandle(UniqueHandle&& other) noexcept : handle_(std::exchange(other.handle_, Handle{})) {}
  UniqueHandle& operator=(UniqueHandle&& other) noexcept {
    if (this != &other) {
      reset();
      handle_ = std::exchange(other.handle_, Handle{});
    }
    return *this;
  }

  [[nodiscard]] Handle get() const noexcept { return handle_; }
  [[nodiscard]] explicit operator bool() const noexcept { return handle_ != Handle{}; }

  [[nodiscard]] Handle release() noexcept { return std::exchange(handle_, Handle{}); }

  void reset(Handle replacement = Handle{}) noexcept {
    if (handle_ != Handle{}) {
      Traits{}(handle_);
    }
    handle_ = replacement;
  }

  // 让 Win32 API 直接写入句柄（如 CreateFileW 的最后一个参数）。
  [[nodiscard]] Handle* put() noexcept {
    reset();
    return &handle_;
  }

 private:
  Handle handle_{};
};

using UniqueKernelHandle = UniqueHandle<HANDLE, CloseKernelHandle>;
using UniqueRegistryKey = UniqueHandle<HKEY, CloseRegistryKey>;
using UniqueWinHttp = UniqueHandle<HINTERNET, CloseWinHttpHandle>;

}  // namespace cw::platform
