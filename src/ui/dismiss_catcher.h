#pragma once

#include <windows.h>

#include <functional>

namespace cw::ui {

/// 抽号结果展示期间的“点击任意位置关闭”全屏拦截层。
///
/// 它是几乎全透明（alpha = 1/255）的置顶分层窗口：存在时鼠标按下会被它接收并回调，
/// 从而“点击任意区域结束显示”。它只在结果展示期间显示，不改变焦点。
class DismissCatcher {
 public:
  explicit DismissCatcher(HINSTANCE instance);
  ~DismissCatcher();
  DismissCatcher(const DismissCatcher&) = delete;
  DismissCatcher& operator=(const DismissCatcher&) = delete;

  bool create();
  void set_on_click(std::function<void()> callback) { on_click_ = std::move(callback); }

  /// 显示在屏幕最上层（包括悬浮轮盘之上）。
  void show_above_all();
  void hide();
  [[nodiscard]] bool visible() const noexcept { return visible_; }
  [[nodiscard]] HWND hwnd() const noexcept { return hwnd_; }

 private:
  static LRESULT CALLBACK wnd_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
  LRESULT handle_message(UINT message, WPARAM wparam, LPARAM lparam);
  void destroy();

  HINSTANCE instance_ = nullptr;
  HWND hwnd_ = nullptr;
  std::function<void()> on_click_;
  bool visible_ = false;
};

}  // namespace cw::ui
