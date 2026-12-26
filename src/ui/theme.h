#pragma once

#include <algorithm>
#include <cstdint>

namespace cw::ui::theme {

// 轮盘画布的逻辑尺寸（96 DPI 为 1:1）。画布左上角为 (0,0)，悬浮球/轮盘中心固定在 (300,480)。
// 画布上方预留了调色盘和抽号卡片的位置，避免窗口在展开 / 收起时改变尺寸。
inline constexpr float kCanvasWidth = 600.0f;
inline constexpr float kCanvasHeight = 700.0f;
inline constexpr float kCenterX = 300.0f;
inline constexpr float kCenterY = 480.0f;

// 轮盘元素以“完整尺寸”(scale = 1.0) 为基准；设置里的“大小”滑块写 config.wheel_scale。
// 默认 0.5 = 用户要求的原先大小的 1/2。范围 0.4–1.0，避免超出固定画布与工作区。
inline constexpr float kWheelScaleMin = 0.4f;
inline constexpr float kWheelScaleMax = 1.0f;
inline constexpr float kWheelScaleDefault = 0.5f;

inline constexpr float kBaseBallRadius = 31.0f;
inline constexpr float kBaseWheelRadius = 168.0f;
inline constexpr float kBaseOrbitRadius = 112.0f;
inline constexpr float kBaseActionRadius = 29.0f;
inline constexpr float kBaseCenterRadius = 26.0f;
inline constexpr float kBaseLabelOffset = 41.0f;

[[nodiscard]] inline constexpr float clamp_wheel_scale(float scale) {
  return std::clamp(scale, kWheelScaleMin, kWheelScaleMax);
}
[[nodiscard]] inline constexpr float ball_radius(float scale) {
  return kBaseBallRadius * clamp_wheel_scale(scale);
}
[[nodiscard]] inline constexpr float wheel_radius(float scale) {
  return kBaseWheelRadius * clamp_wheel_scale(scale);
}
[[nodiscard]] inline constexpr float orbit_radius(float scale) {
  return kBaseOrbitRadius * clamp_wheel_scale(scale);
}
[[nodiscard]] inline constexpr float action_radius(float scale) {
  return kBaseActionRadius * clamp_wheel_scale(scale);
}
[[nodiscard]] inline constexpr float center_radius(float scale) {
  return kBaseCenterRadius * clamp_wheel_scale(scale);
}
[[nodiscard]] inline constexpr float label_offset(float scale) {
  return kBaseLabelOffset * clamp_wheel_scale(scale);
}
/// 小尺寸下标签不能线性缩到 6px：下限 9px，保证可读；随 scale 平滑变化。
[[nodiscard]] inline constexpr float label_font_px(float scale) {
  return std::max(9.0f, 12.4f * clamp_wheel_scale(scale));
}

// 调色盘（只显示在展开且进入批注状态时）与抽号卡片保持原尺寸（可读性），
// 但位置随轮盘大小动态贴到轮盘正上方；两者不同时显示，因此可在同一片上方区域。
inline constexpr float kPaletteWidth = 252.0f;
inline constexpr float kPaletteHeight = 166.0f;
inline constexpr float kPaletteX = kCenterX - kPaletteWidth / 2.0f;
inline constexpr float kPaletteSwatchRadius = 16.0f;
inline constexpr float kPaletteSwatchHitRadius = 21.0f;
inline constexpr float kPaletteDotHitRadius = 19.0f;
[[nodiscard]] inline constexpr float palette_y(float scale) {
  return kCenterY - wheel_radius(scale) - 12.0f - kPaletteHeight;
}

inline constexpr float kPopupWidth = 270.0f;
inline constexpr float kPopupHeight = 132.0f;
inline constexpr float kPopupX = kCenterX - kPopupWidth / 2.0f;
[[nodiscard]] inline constexpr float popup_bottom(float scale) {
  return kCenterY - orbit_radius(scale) - action_radius(scale) - 8.0f;
}
[[nodiscard]] inline constexpr float popup_y(float scale) {
  return popup_bottom(scale) - kPopupHeight;
}

// 颜色（0xRRGGBB）
inline constexpr std::uint32_t kAccent = 0x2563EB;
inline constexpr std::uint32_t kInk = 0x0F172A;
inline constexpr std::uint32_t kMuted = 0x64748B;
inline constexpr std::uint32_t kFaint = 0x94A3B8;
inline constexpr std::uint32_t kHighlight = 0xF59E0B;
inline constexpr std::uint32_t kSettingsBackground = 0xF4F7FB;
inline constexpr std::uint32_t kSettingsCardText = 0x1E293B;

}  // namespace cw::ui::theme
