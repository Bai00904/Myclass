#include "ui/annotation_overlay.h"

#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "platform/app_messages.h"
#include "platform/logging.h"
#include "platform/win32/win_util.h"
#include "ui/draw_util.h"

namespace cw::ui {
namespace {
[[nodiscard]] Gdiplus::PointF to_local(const core::PointF& point, const RECT& origin) {
  return Gdiplus::PointF(static_cast<float>(point.x - origin.left),
                         static_cast<float>(point.y - origin.top));
}
}  // namespace

AnnotationOverlay::AnnotationOverlay(HINSTANCE instance, core::AnnotationDocument& document,
                                     core::AppConfig& config)
    : instance_(instance), document_(document), config_(config) {}

AnnotationOverlay::~AnnotationOverlay() {
  destroy();
}

void AnnotationOverlay::destroy() {
  cancel_current_stroke();
  if (hwnd_ != nullptr) {
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
  visible_ = false;
}

LRESULT CALLBACK AnnotationOverlay::wnd_proc(HWND window, UINT message, WPARAM wparam,
                                              LPARAM lparam) {
  auto* self = reinterpret_cast<AnnotationOverlay*>(GetWindowLongPtrW(window, GWLP_USERDATA));
  if (message == WM_NCCREATE) {
    const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lparam);
    self = reinterpret_cast<AnnotationOverlay*>(create->lpCreateParams);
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

bool AnnotationOverlay::create() {
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = &AnnotationOverlay::wnd_proc;
  wc.hInstance = instance_;
  wc.hCursor = LoadCursorW(nullptr, IDC_CROSS);
  wc.lpszClassName = platform::kOverlayWindowClass;
  RegisterClassExW(&wc);

  hwnd_ = CreateWindowExW(
      WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_NOACTIVATE,
      platform::kOverlayWindowClass, L"ClassWheel 批注层", WS_POPUP, 0, 0, 1, 1, nullptr,
      nullptr, instance_, this);
  if (hwnd_ == nullptr) {
    platform::log_error("AnnotationOverlay: CreateWindowExW failed");
    return false;
  }
  update_screen_rect();
  return canvas_.resize(screen_rect_.right - screen_rect_.left,
                        screen_rect_.bottom - screen_rect_.top);
}

void AnnotationOverlay::update_screen_rect() {
  screen_rect_.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
  screen_rect_.top = GetSystemMetrics(SM_YVIRTUALSCREEN);
  int width = GetSystemMetrics(SM_CXVIRTUALSCREEN);
  int height = GetSystemMetrics(SM_CYVIRTUALSCREEN);
  if (width <= 0 || height <= 0) {
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    screen_rect_ = work;
    width = work.right - work.left;
    height = work.bottom - work.top;
  }
  screen_rect_.right = screen_rect_.left + width;
  screen_rect_.bottom = screen_rect_.top + height;
}

void AnnotationOverlay::cancel_current_stroke() {
  if (drawing_) {
    drawing_ = false;
    current_stroke_ = core::Stroke{};
    if (hwnd_ != nullptr && GetCapture() == hwnd_) {
      ReleaseCapture();
    }
  }
}

void AnnotationOverlay::show_over_content() {
  if (hwnd_ == nullptr) {
    return;
  }
  update_screen_rect();
  const int width = screen_rect_.right - screen_rect_.left;
  const int height = screen_rect_.bottom - screen_rect_.top;
  if (!canvas_.resize(width, height)) {
    platform::log_error("AnnotationOverlay: canvas resize failed");
    return;
  }
  visible_ = true;
  render();
  ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
  SetWindowPos(hwnd_, HWND_TOPMOST, screen_rect_.left, screen_rect_.top, width, height,
               SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void AnnotationOverlay::hide() {
  cancel_current_stroke();
  if (hwnd_ != nullptr) {
    ShowWindow(hwnd_, SW_HIDE);
  }
  visible_ = false;
}

void AnnotationOverlay::refresh() {
  if (visible_) {
    render();
  }
}

void AnnotationOverlay::draw_stroke(Gdiplus::Graphics& g, const core::Stroke& stroke) const {
  if (stroke.points.empty()) {
    return;
  }
  const float width = static_cast<float>(std::max(0.5, stroke.width));
  const Gdiplus::Color color = argb(255, stroke.color);
  if (stroke.points.size() == 1) {
    const Gdiplus::PointF point = to_local(stroke.points.front(), screen_rect_);
    Gdiplus::SolidBrush brush(color);
    const float radius = std::max(0.6f, width * 0.5f);
    g.FillEllipse(&brush, point.X - radius, point.Y - radius, radius * 2.0f, radius * 2.0f);
    return;
  }
  std::vector<Gdiplus::PointF> points;
  points.reserve(stroke.points.size());
  for (const core::PointF& point : stroke.points) {
    points.push_back(to_local(point, screen_rect_));
  }
  Gdiplus::Pen pen(color, width);
  pen.SetLineJoin(Gdiplus::LineJoinRound);
  pen.SetStartCap(Gdiplus::LineCapRound);
  pen.SetEndCap(Gdiplus::LineCapRound);
  g.DrawLines(&pen, points.data(), static_cast<INT>(points.size()));
}

void AnnotationOverlay::render() {
  if (hwnd_ == nullptr || canvas_.width() <= 0) {
    return;
  }
  const int width = screen_rect_.right - screen_rect_.left;
  const int height = screen_rect_.bottom - screen_rect_.top;
  if (canvas_.width() != width || canvas_.height() != height) {
    if (!canvas_.resize(width, height)) {
      return;
    }
  }
  Gdiplus::Graphics& g = canvas_.begin_frame();
  // 关键：分层窗口的鼠标命中基于 alpha；透明画布 (alpha=0) 会让点击穿透，导致批注层
  // 根本收不到 WM_LBUTTONDOWN。把整层 alpha 设为 1/255 后肉眼仍近乎不可见，但整块
  // 虚拟桌面的按下/拖动都能送达本窗口（与 DismissCatcher 的做法一致）。
  canvas_.fill_alpha(1);
  g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
  for (const core::Stroke& stroke : document_.strokes()) {
    draw_stroke(g, stroke);
  }
  if (drawing_) {
    draw_stroke(g, current_stroke_);
  }
  (void)canvas_.present(hwnd_, screen_rect_.left, screen_rect_.top);
}

LRESULT AnnotationOverlay::handle_message(UINT message, WPARAM wparam, LPARAM lparam) {
  switch (message) {
    case WM_MOUSEACTIVATE:
      return MA_NOACTIVATE;
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT paint{};
      BeginPaint(hwnd_, &paint);
      EndPaint(hwnd_, &paint);
      return 0;
    }
    case WM_DISPLAYCHANGE: {
      update_screen_rect();
      const int width = screen_rect_.right - screen_rect_.left;
      const int height = screen_rect_.bottom - screen_rect_.top;
      if (!canvas_.resize(width, height)) {
        return 0;
      }
      if (visible_) {
        render();
        SetWindowPos(hwnd_, HWND_TOPMOST, screen_rect_.left, screen_rect_.top, width, height,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
      }
      return 0;
    }
    case WM_LBUTTONDOWN: {
      if (!visible_) {
        return 0;
      }
      POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
      ClientToScreen(hwnd_, &point);
      if (drawing_) {
        cancel_current_stroke();
      }
      drawing_ = true;
      SetCapture(hwnd_);
      current_stroke_ = core::Stroke{};
      const int color_index = std::clamp(config_.active_color, 0,
                                         static_cast<int>(core::AppConfig::kPaletteCount) - 1);
      const int width_index = std::clamp(config_.active_width, 0,
                                         static_cast<int>(core::AppConfig::kPenWidthCount) - 1);
      current_stroke_.color = config_.palette[static_cast<std::size_t>(color_index)];
      // 把 96 DPI 的逻辑粗细换算成当前笔尖所在显示器的物理像素，保证不同缩放下的笔感一致。
      const double scale = platform::dpi_scale_at_point(point);
      current_stroke_.width =
          config_.pen_widths[static_cast<std::size_t>(width_index)] * scale;
      current_stroke_.points.push_back(core::PointF{static_cast<double>(point.x),
                                                    static_cast<double>(point.y)});
      render();
      return 0;
    }
    case WM_MOUSEMOVE: {
      if (!drawing_) {
        return 0;
      }
      POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
      ClientToScreen(hwnd_, &point);
      const core::PointF last = current_stroke_.points.back();
      const double dx = static_cast<double>(point.x) - last.x;
      const double dy = static_cast<double>(point.y) - last.y;
      // 过滤 1 像素以内的抖动，减少无效点与重绘次数；GDI+ 圆角连接负责平滑。
      if (dx * dx + dy * dy >= 1.0) {
        current_stroke_.points.push_back(core::PointF{static_cast<double>(point.x),
                                                      static_cast<double>(point.y)});
        render();
      }
      return 0;
    }
    case WM_LBUTTONUP: {
      if (!drawing_) {
        return 0;
      }
      POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
      ClientToScreen(hwnd_, &point);
      const core::PointF last = current_stroke_.points.back();
      if (static_cast<double>(point.x) != last.x || static_cast<double>(point.y) != last.y) {
        current_stroke_.points.push_back(core::PointF{static_cast<double>(point.x),
                                                      static_cast<double>(point.y)});
      }
      drawing_ = false;
      core::Stroke completed = std::move(current_stroke_);
      current_stroke_ = core::Stroke{};
      if (GetCapture() == hwnd_) {
        ReleaseCapture();
      }
      if (!completed.points.empty()) {
        document_.add_stroke(std::move(completed));
        if (on_document_changed_) {
          on_document_changed_();
        }
      }
      render();
      return 0;
    }
    case WM_CAPTURECHANGED: {
      if (drawing_) {
        // 焦点被其它窗口抢走等异常情况：放弃未完成的一笔，不把半截线写进文档。
        drawing_ = false;
        current_stroke_ = core::Stroke{};
        render();
      }
      return 0;
    }
    case WM_RBUTTONDOWN:
      return 0;
    default:
      return DefWindowProcW(hwnd_, message, wparam, lparam);
  }
}

}  // namespace cw::ui

namespace cw::ui {

bool AnnotationOverlay::save_preview(const std::wstring& path) {
  return canvas_.save_png(path);
}

}  // namespace cw::ui
