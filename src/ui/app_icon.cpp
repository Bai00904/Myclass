#include "ui/app_icon.h"

#include <algorithm>
#include <cmath>

#include "cw_assets.h"
#include "ui/draw_util.h"
#include "ui/layered_canvas.h"
#include "ui/svg_icon.h"

namespace cw::ui {

HICON create_app_icon(int pixel_size) {
  pixel_size = std::clamp(pixel_size, 16, 256);
  LayeredCanvas canvas;
  if (!canvas.resize(pixel_size, pixel_size)) {
    return nullptr;
  }
  auto& g = canvas.begin_frame();
  g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

  const float s = static_cast<float>(pixel_size);
  const float cx = s * 0.5f;
  const float cy = s * 0.5f;
  const float radius = s * 0.465f;

  Gdiplus::LinearGradientBrush body(
      Gdiplus::PointF(cx - radius * 0.7f, cy - radius), Gdiplus::PointF(cx + radius * 0.6f, cy + radius),
      argb(255, 0xF8FAFC), argb(255, 0xC3CCD8));
  g.FillEllipse(&body, cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);

  Gdiplus::Pen rim(argb(255, 0x7C8A9D), std::max(1.0f, s * 0.04f));
  g.DrawEllipse(&rim, cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);

  const auto icon = SvgIcon::parse(cw::assets::kBallSvg);
  if (icon) {
    IconPaint paint;
    paint.alpha_scale = 2.05f;
    paint.fill_override = 0x334155;
    paint.stroke_override = 0x334155;
    icon->draw(g, cx, cy, s * 0.58f, paint);
  } else {
    draw_text_centered(g, L"课", cx, cy, s * 0.5f, Gdiplus::FontStyleBold,
                       Gdiplus::Color(245, 51, 65, 85));
  }

  HBITMAP mask = CreateBitmap(pixel_size, pixel_size, 1, 1, nullptr);
  ICONINFO info{};
  info.fIcon = TRUE;
  info.hbmColor = canvas.hbitmap();
  info.hbmMask = mask;
  const HICON handle = CreateIconIndirect(&info);
  if (mask != nullptr) {
    DeleteObject(mask);
  }
  return handle;
}

}  // namespace cw::ui
