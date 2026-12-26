#include "ui/layered_canvas.h"

#include <cstring>
#include <string_view>
#include <vector>

namespace cw::ui {

LayeredCanvas::~LayeredCanvas() {
  release();
}

void LayeredCanvas::release() {
  graphics_.reset();
  bitmap_wrapper_.reset();
  if (memory_dc_ != nullptr) {
    if (old_bitmap_ != nullptr) {
      SelectObject(memory_dc_, old_bitmap_);
      old_bitmap_ = nullptr;
    }
    if (bitmap_ != nullptr) {
      DeleteObject(bitmap_);
      bitmap_ = nullptr;
    }
    DeleteDC(memory_dc_);
    memory_dc_ = nullptr;
  }
  bits_ = nullptr;
  width_ = 0;
  height_ = 0;
}

bool LayeredCanvas::resize(int width, int height) {
  if (width <= 0 || height <= 0) {
    return false;
  }
  if (width == width_ && height == height_ && memory_dc_ != nullptr) {
    return true;
  }
  release();

  memory_dc_ = CreateCompatibleDC(nullptr);
  if (memory_dc_ == nullptr) {
    return false;
  }

  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = width;
  info.bmiHeader.biHeight = -height;  // top-down，与 GDI+ 的扫描线顺序一致
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;

  bitmap_ = CreateDIBSection(memory_dc_, &info, DIB_RGB_COLORS, &bits_, nullptr, 0);
  if (bitmap_ == nullptr || bits_ == nullptr) {
    release();
    return false;
  }
  old_bitmap_ = SelectObject(memory_dc_, bitmap_);
  std::memset(bits_, 0, static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u);

  bitmap_wrapper_ = std::make_unique<Gdiplus::Bitmap>(
      width, height, width * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(bits_));
  if (bitmap_wrapper_->GetLastStatus() != Gdiplus::Ok) {
    release();
    return false;
  }
  graphics_ = std::make_unique<Gdiplus::Graphics>(bitmap_wrapper_.get());
  graphics_->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
  graphics_->SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
  graphics_->SetCompositingQuality(Gdiplus::CompositingQualityHighQuality);
  graphics_->SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
  graphics_->SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
  width_ = width;
  height_ = height;
  return true;
}

Gdiplus::Graphics& LayeredCanvas::begin_frame() {
  graphics_->ResetTransform();
  graphics_->ResetClip();
  graphics_->Clear(Gdiplus::Color(0, 0, 0, 0));
  return *graphics_;
}

bool LayeredCanvas::present(HWND window, int x, int y) const {
  if (window == nullptr || memory_dc_ == nullptr) {
    return false;
  }
  POINT destination{x, y};
  POINT source{0, 0};
  SIZE size{width_, height_};
  BLENDFUNCTION blend{};
  blend.BlendOp = AC_SRC_OVER;
  blend.BlendFlags = 0;
  blend.SourceConstantAlpha = 255;
  blend.AlphaFormat = AC_SRC_ALPHA;
  return UpdateLayeredWindow(window, nullptr, &destination, &size, memory_dc_, &source, 0,
                             &blend, ULW_ALPHA) != FALSE;
}

bool LayeredCanvas::save_png(const std::wstring& path) const {
  if (bitmap_wrapper_ == nullptr) {
    return false;
  }
  UINT encoder_count = 0;
  UINT encoder_bytes = 0;
  Gdiplus::GetImageEncodersSize(&encoder_count, &encoder_bytes);
  if (encoder_count == 0 || encoder_bytes == 0) {
    return false;
  }
  std::vector<BYTE> buffer(encoder_bytes);
  auto* encoders = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buffer.data());
  if (Gdiplus::GetImageEncoders(encoder_count, encoder_bytes, encoders) != Gdiplus::Ok) {
    return false;
  }
  for (UINT i = 0; i < encoder_count; ++i) {
    if (encoders[i].MimeType != nullptr &&
        std::wstring_view(encoders[i].MimeType) == L"image/png") {
      return bitmap_wrapper_->Save(path.c_str(), &encoders[i].Clsid, nullptr) == Gdiplus::Ok;
    }
  }
  return false;
}

}  // namespace cw::ui

namespace cw::ui {

void LayeredCanvas::fill_alpha(std::uint8_t alpha) {
  if (bits_ == nullptr) {
    return;
  }
  auto* bytes = static_cast<std::uint8_t*>(bits_);
  const std::size_t pixels = static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_);
  for (std::size_t i = 0; i < pixels; ++i) {
    bytes[i * 4 + 3] = alpha;
  }
}

}  // namespace cw::ui
