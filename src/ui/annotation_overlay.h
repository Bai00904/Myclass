#pragma once

#include <windows.h>

#include <functional>
#include <vector>

#include "core/annotation.h"
#include "core/config.h"
#include "ui/layered_canvas.h"

namespace cw::ui {

/// 覆盖整个虚拟桌面的屏幕批注层。
///
/// - 仅在“批注状态”显示；隐藏时保留 AnnotationDocument 中的笔迹记录；
/// - 可见时是置顶分层窗口，但在 z-order 上位于悬浮轮盘之下（由 Application 保证），
///   因此在轮盘/调色盘上点击不会误画线；
/// - 左键按下 → 拖动 → 松开形成一笔；松开时才提交到文档（可撤销）。
class AnnotationOverlay {
 public:
  AnnotationOverlay(HINSTANCE instance, core::AnnotationDocument& document,
                    core::AppConfig& config);
  ~AnnotationOverlay();
  AnnotationOverlay(const AnnotationOverlay&) = delete;
  AnnotationOverlay& operator=(const AnnotationOverlay&) = delete;

  bool create();
  /// 显示并置顶（调用方随后要把轮盘重新抬到它上面）。
  void show_over_content();
  void hide();
  void refresh();
  [[nodiscard]] bool visible() const noexcept { return visible_; }
  [[nodiscard]] HWND hwnd() const noexcept { return hwnd_; }

  /// 一笔提交后回调（让轮盘刷新“撤销/清屏”按钮的可用状态）。
  void set_on_document_changed(std::function<void()> callback) {
    on_document_changed_ = std::move(callback);
  }

  /// 开发预览：把最近一帧批注层保存成 PNG。
  [[nodiscard]] bool save_preview(const std::wstring& path);

 private:
  static LRESULT CALLBACK wnd_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
  LRESULT handle_message(UINT message, WPARAM wparam, LPARAM lparam);
  void update_screen_rect();
  void render();
  void draw_stroke(Gdiplus::Graphics& g, const core::Stroke& stroke) const;
  void cancel_current_stroke();
  void destroy();

  HINSTANCE instance_ = nullptr;
  HWND hwnd_ = nullptr;
  core::AnnotationDocument& document_;
  core::AppConfig& config_;
  std::function<void()> on_document_changed_;
  LayeredCanvas canvas_;
  RECT screen_rect_{};
  bool visible_ = false;
  bool drawing_ = false;
  core::Stroke current_stroke_;
};

}  // namespace cw::ui
