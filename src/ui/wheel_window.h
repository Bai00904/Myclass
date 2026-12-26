#pragma once

#include <windows.h>

#include <functional>
#include <memory>
#include <random>

#include "core/config.h"
#include "core/draw_session.h"

namespace cw::ui {

/// 半透明悬浮球 + 六功能径向轮盘（分层窗口，无焦点抢占）。
///
/// 交互：
///  - 收起状态：单击悬浮球展开；按住拖动可移动（位置写入配置）。
///  - 展开状态：顺时针（从顶部开始）依次展开六个按钮；点击中心收起时逆时针收起。
///  - 点击“批注”后显示六色调色盘 + 三档粗细，选择会写入 AppConfig.active_*。
///  - 点击“抽取学号”触发跳字动画（候选逐渐减速），最终作为有结果高亮 0.6 秒。
///    结果展示期间由 Application 的 DismissCatcher 拦截任意点击后调用 dismiss_roll()。
///
/// 数据所有权：本类只引用 AppConfig / DrawSession / std::mt19937，不拥有它们。
class WheelWindow {
 public:
  struct Callbacks {
    std::function<void(int action_index)> on_action;  ///< 0..5 见 kActionLabels
    std::function<void()> on_collapse_started;        ///< 中心点击开始收起（应用据此退出批注）
    std::function<void()> on_collapse_finished;       ///< 收起完成（应用借此重置抽取临时列表）
    std::function<void()> on_modal_begin;             ///< 抽号开始：显示点击拦截层
    std::function<void()> on_modal_end;               ///< 抽号结束/取消：隐藏点击拦截层
    std::function<void()> on_position_changed;        ///< 拖动结束：持久化悬浮球位置
    std::function<void()> on_pen_changed;             ///< 调色盘选择改变：持久化 active_*
    std::function<void()> on_show_settings_request;   ///< 第二个实例唤起设置
    std::function<void()> on_taskbar_restarted;       ///< Explorer 重启后重新添加托盘图标
    std::function<bool(int action_index)> is_action_enabled;  ///< 撤销/清屏的禁用状态
    std::function<bool(UINT, WPARAM, LPARAM)> on_message;     ///< 给托盘回调等外部消息一个入口
  };

  WheelWindow(HINSTANCE instance, core::AppConfig& config, core::DrawSession& session,
              std::mt19937& rng, Callbacks callbacks);
  ~WheelWindow();
  WheelWindow(const WheelWindow&) = delete;
  WheelWindow& operator=(const WheelWindow&) = delete;

  [[nodiscard]] bool create();
  void destroy();

  [[nodiscard]] HWND hwnd() const noexcept;
  [[nodiscard]] POINT ball_center() const noexcept;  ///< 屏幕物理像素中心

  /// 进入/退出批注状态时同步（控制调色盘可见性与“批注”按钮高亮）。
  void set_annotating(bool annotating);

  /// 开始一轮抽取；名单为空时返回 false（由应用提示用户）。
  [[nodiscard]] bool begin_roll();
  /// 取消/关闭抽号展示；若抽取尚未完成则不会从临时列表中移除任何学生。
  void dismiss_roll();
  [[nodiscard]] bool roll_active() const noexcept;

  /// 配置或外部文档状态改变后重绘（如撤销/清屏按钮可用性）。
  void invalidate();

  /// 开发预览：直接渲染五种典型状态到 PNG（不经过屏幕截图），用于视觉回归检查。
  [[nodiscard]] bool save_previews(const std::wstring& directory);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace cw::ui
