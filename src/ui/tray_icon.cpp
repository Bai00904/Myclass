#include "ui/tray_icon.h"

#include <shellapi.h>

#include <algorithm>

#include "platform/app_messages.h"
#include "platform/logging.h"
#include "platform/win32/win_util.h"

namespace cw::ui {
namespace {

[[nodiscard]] NOTIFYICONDATAW make_data(HWND owner, HICON icon) {
  NOTIFYICONDATAW data{};
  data.cbSize = sizeof(data);
  data.hWnd = owner;
  data.uID = TrayIcon::kIconId;
  data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
  data.uCallbackMessage = TrayIcon::kCallbackMessage;
  data.hIcon = icon;
  const std::size_t length =
      std::min<std::size_t>(std::size(platform::kTrayIconTip) - 1, std::size(data.szTip) - 1);
  wcsncpy_s(data.szTip, platform::kTrayIconTip, length);
  return data;
}

}  // namespace

TrayIcon::TrayIcon(HWND owner, HICON icon, Callbacks callbacks)
    : owner_(owner), icon_(icon), callbacks_(std::move(callbacks)) {}

TrayIcon::~TrayIcon() {
  remove();
}

bool TrayIcon::install() {
  if (owner_ == nullptr) {
    return false;
  }
  NOTIFYICONDATAW data = make_data(owner_, icon_);
  installed_ = Shell_NotifyIconW(NIM_ADD, &data) != FALSE;
  if (!installed_) {
    platform::log_warn("Shell_NotifyIconW(NIM_ADD) failed: " +
                       platform::narrow(platform::last_error_text(GetLastError())));
  }
  return installed_;
}

void TrayIcon::remove() {
  if (!installed_) {
    return;
  }
  NOTIFYICONDATAW data{};
  data.cbSize = sizeof(data);
  data.hWnd = owner_;
  data.uID = kIconId;
  Shell_NotifyIconW(NIM_DELETE, &data);
  installed_ = false;
}

void TrayIcon::show_context_menu() {
  HMENU menu = CreatePopupMenu();
  if (menu == nullptr) {
    return;
  }
  AppendMenuW(menu, MF_STRING, 1, L"打开设置");
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING, 2, L"退出 ClassWheel");

  POINT point{};
  GetCursorPos(&point);
  // 让菜单拥有前台，点击空白处才会自动关闭。
  SetForegroundWindow(owner_);
  const BOOL chosen = TrackPopupMenuEx(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | TPM_RETURNCMD,
                                       point.x, point.y, owner_, nullptr);
  PostMessageW(owner_, WM_NULL, 0, 0);
  DestroyMenu(menu);

  if (chosen == 1) {
    if (callbacks_.on_open_settings) callbacks_.on_open_settings();
  } else if (chosen == 2) {
    if (callbacks_.on_exit) callbacks_.on_exit();
  }
}

bool TrayIcon::handle_message(WPARAM /*wparam*/, LPARAM lparam) {
  switch (static_cast<UINT>(lparam)) {
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
      if (callbacks_.on_open_settings) callbacks_.on_open_settings();
      return true;
    case WM_RBUTTONUP:
    case WM_CONTEXTMENU:
      show_context_menu();
      return true;
    default:
      return false;
  }
}

}  // namespace cw::ui
