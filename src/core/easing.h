#pragma once

#include <algorithm>

namespace cw::core {

[[nodiscard]] inline constexpr double clamp01(double value) {
  return value < 0.0 ? 0.0 : (value > 1.0 ? 1.0 : value);
}

[[nodiscard]] inline constexpr double lerp(double from, double to, double t) {
  return from + (to - from) * t;
}

[[nodiscard]] inline constexpr double ease_out_cubic(double t) {
  t = clamp01(t);
  const double u = 1.0 - t;
  return 1.0 - u * u * u;
}

[[nodiscard]] inline constexpr double ease_in_cubic(double t) {
  t = clamp01(t);
  return t * t * t;
}

[[nodiscard]] inline constexpr double ease_in_out_cubic(double t) {
  t = clamp01(t);
  if (t < 0.5) {
    return 4.0 * t * t * t;
  }
  const double u = -2.0 * t + 2.0;
  return 1.0 - (u * u * u) * 0.5;
}

[[nodiscard]] inline constexpr double ease_out_quint(double t) {
  t = clamp01(t);
  const double u = 1.0 - t;
  return 1.0 - u * u * u * u * u;
}

[[nodiscard]] inline constexpr double ease_in_quint(double t) {
  t = clamp01(t);
  return t * t * t * t * t;
}

/// 带一点回弹的缓出：按钮展开到目标位置时会轻微越过再收回。
[[nodiscard]] inline constexpr double ease_out_back(double t, double overshoot = 1.70158) {
  t = clamp01(t);
  const double u = t - 1.0;
  const double c3 = overshoot + 1.0;
  return 1.0 + c3 * u * u * u + overshoot * u * u;
}

/// 带一点反向蓄力的缓入：收起时先略微向外、再加速回到中心。
[[nodiscard]] inline constexpr double ease_in_back(double t, double overshoot = 1.70158) {
  t = clamp01(t);
  const double c3 = overshoot + 1.0;
  return c3 * t * t * t - overshoot * t * t;
}

}  // namespace cw::core
