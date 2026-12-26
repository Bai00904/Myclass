#pragma once

#include <windows.h>

#include <functional>
#include <memory>
#include <string>

#include "core/config.h"
#include "core/roster.h"

namespace cw::ui {

/// 设置窗口（单页三段式）：
///   抽取名单（表格 + 增删改）/ 批注调色盘（六色 ChooseColor）/ 启动与更新（自启动、确认开关、GitHub 更新检查）。
/// 关闭按钮、最小化按钮都只是隐藏到托盘；真正销毁发生在应用退出时。
class SettingsWindow {
 public:
  struct Callbacks {
    /// 保存并应用新名单；失败时写入错误信息。Application 负责写盘 + 重置抽取会话。
    std::function<bool(const core::Roster&, std::wstring& error)> apply_roster;
    /// 保存并应用新配置（调色盘、选中的颜色/粗细、更新地址、确认开关）。
    std::function<bool(const core::AppConfig&, std::wstring& error)> apply_config;
  };

  SettingsWindow(HINSTANCE instance, core::Roster roster, core::AppConfig config, Callbacks callbacks,
                 HICON icon, std::wstring data_dir);
  ~SettingsWindow();
  SettingsWindow(const SettingsWindow&) = delete;
  SettingsWindow& operator=(const SettingsWindow&) = delete;

  [[nodiscard]] bool create();
  void show_and_focus();
  void hide();
  void destroy();
  [[nodiscard]] HWND hwnd() const noexcept;

  /// 开发预览：把当前窗口（含子控件）用 PrintWindow 输出为 PNG。
  [[nodiscard]] bool save_preview(const std::wstring& path);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace cw::ui
