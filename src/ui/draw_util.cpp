#include "ui/draw_util.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <utility>

namespace cw::ui {
namespace {

using FontCache = std::map<std::pair<int, int>, std::unique_ptr<Gdiplus::Font>>;

[[nodiscard]] FontCache& font_cache() {
  static FontCache cache;
  return cache;
}

}  // namespace

Gdiplus::Color argb(int alpha, std::uint32_t rgb) {
  const int a = std::clamp(alpha, 0, 255);
  return Gdiplus::Color(static_cast<BYTE>(a), static_cast<BYTE>((rgb >> 16) & 0xFF),
                        static_cast<BYTE>((rgb >> 8) & 0xFF), static_cast<BYTE>(rgb & 0xFF));
}

Gdiplus::Color with_alpha(const Gdiplus::Color& color, int alpha) {
  return Gdiplus::Color(static_cast<BYTE>(std::clamp(alpha, 0, 255)), color.GetR(),
                        color.GetG(), color.GetB());
}

void build_rounded_rect_path(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& rect,
                             float radius) {
  path.Reset();
  const float limit = std::min(rect.Width, rect.Height) * 0.5f;
  const float r = std::clamp(radius, 0.0f, std::max(limit, 0.0f));
  if (r <= 0.01f) {
    path.AddRectangle(rect);
    return;
  }
  const float d = r * 2.0f;
  path.AddArc(rect.X, rect.Y, d, d, 180.0f, 90.0f);
  path.AddArc(rect.GetRight() - d, rect.Y, d, d, 270.0f, 90.0f);
  path.AddArc(rect.GetRight() - d, rect.GetBottom() - d, d, d, 0.0f, 90.0f);
  path.AddArc(rect.X, rect.GetBottom() - d, d, d, 90.0f, 90.0f);
  path.CloseFigure();
}

void fill_soft_shadow(Gdiplus::Graphics& g, Gdiplus::GraphicsPath& expanded_path,
                      const Gdiplus::PointF& center, int alpha) {
  if (alpha <= 0) {
    return;
  }
  Gdiplus::PathGradientBrush brush(&expanded_path);
  if (brush.GetLastStatus() != Gdiplus::Ok) {
    return;
  }
  brush.SetCenterColor(Gdiplus::Color(static_cast<BYTE>(std::clamp(alpha, 0, 255)), 0, 0, 0));
  Gdiplus::Color surround[] = {Gdiplus::Color(0, 0, 0, 0)};
  int count = 1;
  brush.SetSurroundColors(surround, &count);
  brush.SetCenterPoint(center);
  g.FillPath(&brush, &expanded_path);
}

const Gdiplus::Font* cached_text_font(float pixel_size, int font_style) {
  // 0.25px 量化，避免动画中因浮点大小产生过多缓存项。
  const int size_key = std::clamp(static_cast<int>(std::lround(pixel_size * 4.0f)), 1, 8192);
  const auto key = std::make_pair(size_key, font_style);
  FontCache& cache = font_cache();
  const auto found = cache.find(key);
  if (found != cache.end()) {
    return found->second.get();
  }
  const float quantized = static_cast<float>(size_key) / 4.0f;
  auto font = std::make_unique<Gdiplus::Font>(L"Microsoft YaHei UI", quantized, font_style,
                                               Gdiplus::UnitPixel);
  if (font->GetLastStatus() != Gdiplus::Ok) {
    font = std::make_unique<Gdiplus::Font>(L"Segoe UI", quantized, font_style,
                                           Gdiplus::UnitPixel);
  }
  const Gdiplus::Font* pointer = font.get();
  cache.emplace(key, std::move(font));
  return pointer;
}

void clear_drawing_caches() {
  font_cache().clear();
}

void draw_text(Gdiplus::Graphics& g, std::wstring_view text, const Gdiplus::RectF& rect,
               float pixel_size, int font_style, const Gdiplus::Color& color,
               Gdiplus::StringAlignment horizontal, Gdiplus::StringAlignment vertical) {
  if (text.empty() || pixel_size <= 0.0f || color.GetA() == 0) {
    return;
  }
  const Gdiplus::Font* font = cached_text_font(pixel_size, font_style);
  if (font == nullptr || font->GetLastStatus() != Gdiplus::Ok) {
    return;
  }
  Gdiplus::StringFormat format(Gdiplus::StringFormat::GenericTypographic());
  format.SetAlignment(horizontal);
  format.SetLineAlignment(vertical);
  format.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
  format.SetTrimming(Gdiplus::StringTrimmingNone);
  Gdiplus::SolidBrush brush(color);
  g.DrawString(text.data(), static_cast<INT>(text.size()), font, rect, &format, &brush);
}

void draw_text_centered(Gdiplus::Graphics& g, std::wstring_view text, float center_x,
                        float center_y, float pixel_size, int font_style,
                        const Gdiplus::Color& color) {
  const Gdiplus::RectF rect(center_x - 260.0f, center_y - 80.0f, 520.0f, 160.0f);
  draw_text(g, text, rect, pixel_size, font_style, color, Gdiplus::StringAlignmentCenter,
            Gdiplus::StringAlignmentCenter);
}

float measure_text_width(Gdiplus::Graphics& g, std::wstring_view text, float pixel_size,
                         int font_style) {
  if (text.empty()) {
    return 0.0f;
  }
  const Gdiplus::Font* font = cached_text_font(pixel_size, font_style);
  if (font == nullptr) {
    return 0.0f;
  }
  Gdiplus::StringFormat format(Gdiplus::StringFormat::GenericTypographic());
  format.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
  Gdiplus::RectF bounds;
  g.MeasureString(text.data(), static_cast<INT>(text.size()), font,
                  Gdiplus::PointF(0.0f, 0.0f), &format, &bounds);
  return bounds.Width;
}

void draw_text_fit(Gdiplus::Graphics& g, std::wstring_view text, const Gdiplus::RectF& rect,
                   float preferred_size, float minimum_size, int font_style,
                   const Gdiplus::Color& color) {
  float size = preferred_size;
  while (size > minimum_size) {
    const float width = measure_text_width(g, text, size, font_style);
    if (width <= rect.Width) {
      break;
    }
    size = std::max(minimum_size, size - 1.0f);
  }
  draw_text(g, text, rect, size, font_style, color, Gdiplus::StringAlignmentCenter,
            Gdiplus::StringAlignmentCenter);
}

}  // namespace cw::ui
