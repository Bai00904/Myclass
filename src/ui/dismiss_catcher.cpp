#include "ui/dismiss_catcher.h"

#include <algorithm>

#include "platform/app_messages.h"

namespace cw::ui {

DismissCatcher::DismissCatcher(HINSTANCE instance) : instance_(instance) {}

DismissCatcher::~DismissCatcher() {
  destroy();
}

void DismissCatcher::destroy() {
  if (hwnd_ != nullptr) {
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
  visible_ = false;
}

LRESULT CALLBACK DismissCatcher::wnd_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
  auto* self = reinterpret_cast<DismissCatcher*>(GetWindowLongPtrW(window, GWLP_USERDATA));
  if (message == WM_NCCREATE) {
    const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lparam);
    self = reinterpret_cast<DismissCatcher*>(create->lpCreateParams);
    SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    if (self != nullptr) {
      self->hwnd_ = window;
    }
  }
  if (self != nullptr) {
    return self->handle_message(message, wparam, lparam);
  }
  return DefWindowProcW(window, message, wparam, lparam);
}

LRESULT DismissCatcher::handle_message(UINT message, WPARAM wparam, LPARAM lparam) {
  switch (message) {
    case WM_MOUSEACTIVATE:
      return MA_NOACTIVATE;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
    case WM_XBUTTONDOWN:
      if (on_click_) {
        on_click_();
      }
      return 0;
    case WM_ERASEBKGND:
      return 1;
    default:
      return DefWindowProcW(hwnd_, message, wparam, lparam);
  }
}

bool DismissCatcher::create() {
  if (hwnd_ != nullptr) {
    return true;
  }
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = &DismissCatcher::wnd_proc;
  wc.hInstance = instance_;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
  wc.lpszClassName = platform::kCatcherWindowClass;
  RegisterClassExW(&wc);  // 重复注册（ERROR_CLASS_ALREADY_EXISTS）不算错误

  hwnd_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_NOACTIVATE,
                          platform::kCatcherWindowClass, L"", WS_POPUP, 0, 0, 1, 1, nullptr,
                          nullptr, instance_, this);
  if (hwnd_ == nullptr) {
    return false;
  }
  // 1/255 的黑色：肉眼几乎不可见，但 alpha 不为 0，因此能可靠地接收鼠标按下。
  SetLayeredWindowAttributes(hwnd_, RGB(0, 0, 0), 1, LWA_ALPHA);
  return true;
}

void DismissCatcher::show_above_all() {
  if (hwnd_ == nullptr) {
    return;
  }
  const int x = GetSystemMetrics(SM_XVIRTUALSCREEN);
  const int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
  const int width = GetSystemMetrics(SM_CXVIRTUALSCREEN);
  const int height = GetSystemMetrics(SM_CYVIRTUALSCREEN);
  SetWindowPos(hwnd_, HWND_TOPMOST, x, y, width, height, SWP_SHOWWINDOW | SWP_NOACTIVATE);
  visible_ = true;
}

void DismissCatcher::hide() {
  if (hwnd_ != nullptr) {
    ShowWindow(hwnd_, SW_HIDE);
  }
  visible_ = false;
}

}  // namespace cw::ui
