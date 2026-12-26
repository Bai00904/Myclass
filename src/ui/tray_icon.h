#pragma once

#include <windows.h>

#include <functional>

namespace cw::ui {

/// 托盘图标 + 右键菜单（打开设置 / 退出）。
/// 回调消息发到 owner 窗口；owner 的 WndProc 需把收到的消息转发给 handle_message()。
class TrayIcon {
 public:
  struct Callbacks {
    std::function<void()> on_open_settings;
    std::function<void()> on_exit;
  };

  static constexpr UINT kCallbackMessage = WM_APP + 0x51;
  static constexpr UINT kIconId = 1;

  TrayIcon(HWND owner, HICON icon, Callbacks callbacks);
  ~TrayIcon();
  TrayIcon(const TrayIcon&) = delete;
  TrayIcon& operator=(const TrayIcon&) = delete;

  bool install();
  void remove();
  bool handle_message(WPARAM wparam, LPARAM lparam);

 private:
  void show_context_menu();

  HWND owner_ = nullptr;
  HICON icon_ = nullptr;
  Callbacks callbacks_;
  bool installed_ = false;
};

}  // namespace cw::ui
