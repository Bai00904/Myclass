#pragma once

#include <windows.h>

namespace cw::ui {

/// 用内嵌的悬浮球 SVG 现场渲染一枚 HICON（托盘 / 窗口 / 对话框共用）。
/// 返回的 HICON 由调用方 DestroyIcon；失败时返回 nullptr。
[[nodiscard]] HICON create_app_icon(int pixel_size);

}  // namespace cw::ui
