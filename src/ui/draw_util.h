#pragma once

#include "ui/gdi_common.h"

#include <cstdint>
#include <string_view>

namespace cw::ui {

[[nodiscard]] Gdiplus::Color argb(int alpha, std::uint32_t rgb);
[[nodiscard]] Gdiplus::Color with_alpha(const Gdiplus::Color& color, int alpha);

/// 生成圆角矩形路径（重置 path 后写入）；radius 会按短边的一半夹住。
void build_rounded_rect_path(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& rect, float radius);

/// 在已经按 spread 放大的轮廓路径内，用 PathGradientBrush 画一圈柔和阴影光晕。
void fill_soft_shadow(Gdiplus::Graphics& g, Gdiplus::GraphicsPath& expanded_path,
                      const Gdiplus::PointF& center, int alpha);

/// 缓存并返回按像素大小/字形样式索引的 GDI+ Font（UI 线程使用；退出前调用 clear_drawing_caches）。
[[nodiscard]] const Gdiplus::Font* cached_text_font(float pixel_size, int font_style);

/// 在 GdiplusShutdown 之前释放缓存的 GDI+ 对象。
void clear_drawing_caches();

void draw_text(Gdiplus::Graphics& g, std::wstring_view text, const Gdiplus::RectF& rect,
               float pixel_size, int font_style, const Gdiplus::Color& color,
               Gdiplus::StringAlignment horizontal, Gdiplus::StringAlignment vertical);

void draw_text_centered(Gdiplus::Graphics& g, std::wstring_view text, float center_x,
                        float center_y, float pixel_size, int font_style,
                        const Gdiplus::Color& color);

[[nodiscard]] float measure_text_width(Gdiplus::Graphics& g, std::wstring_view text,
                                       float pixel_size, int font_style);

/// 在 rect 里居中绘制，必要时自动缩小字号以适配宽度。
void draw_text_fit(Gdiplus::Graphics& g, std::wstring_view text, const Gdiplus::RectF& rect,
                   float preferred_size, float minimum_size, int font_style,
                   const Gdiplus::Color& color);

}  // namespace cw::ui
