#pragma once

#include "ui/gdi_common.h"

#include <memory>
#include <string>

namespace cw::ui {

/// 32bpp 预乘 Alpha 的 DIB 画布 + UpdateLayeredWindow。
///
/// 所有浮层窗口共用：每帧 Clear 为全透明，用 GDI+ 抗锯齿绘制，然后一次性提交。
/// 透明像素 (alpha == 0) 会自动让鼠标消息穿透到下层窗口，这是悬浮球交互的基础。
class LayeredCanvas {
 public:
  LayeredCanvas() = default;
  ~LayeredCanvas();
  LayeredCanvas(const LayeredCanvas&) = delete;
  LayeredCanvas& operator=(const LayeredCanvas&) = delete;

  [[nodiscard]] bool resize(int width, int height);
  void release();

  /// 开始一帧：清空为透明、重置变换与裁剪，返回可绘制的 Graphics。
  [[nodiscard]] Gdiplus::Graphics& begin_frame();

  [[nodiscard]] int width() const noexcept { return width_; }
  [[nodiscard]] int height() const noexcept { return height_; }
  [[nodiscard]] HBITMAP hbitmap() const noexcept { return bitmap_; }
  [[nodiscard]] HDC memory_dc() const noexcept { return memory_dc_; }

  /// 强制把整幅画布的 alpha 设为指定值（用于把 GDI PrintWindow 输出转成不透明 PNG）。
  void fill_alpha(std::uint8_t alpha);

  /// 提交画布并（可选地）移动窗口到屏幕坐标 (x, y)。
  [[nodiscard]] bool present(HWND window, int x, int y) const;

  /// 把最近一帧保存为 PNG（开发预览 / 视觉回归用，不依赖屏幕截图权限）。
  [[nodiscard]] bool save_png(const std::wstring& path) const;

 private:
  HDC memory_dc_ = nullptr;
  HBITMAP bitmap_ = nullptr;
  HGDIOBJ old_bitmap_ = nullptr;
  void* bits_ = nullptr;
  int width_ = 0;
  int height_ = 0;
  std::unique_ptr<Gdiplus::Bitmap> bitmap_wrapper_;
  std::unique_ptr<Gdiplus::Graphics> graphics_;
};

}  // namespace cw::ui
