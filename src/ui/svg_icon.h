#pragma once

#include "ui/gdi_common.h"

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace cw::ui {

/// 图标着色参数。alpha_scale 会乘以 SVG 源文件里的 fill-opacity / stroke-opacity。
struct IconPaint {
  float alpha_scale = 1.0f;
  std::optional<std::uint32_t> fill_override;
  std::optional<std::uint32_t> stroke_override;
  /// <text> 的字形颜色。部分图标（下课、设置、抽取学号）的文字位于被着色填充的形状之上，
  /// 需要单独改为浅色以保证可读。为空时沿用 SVG 自己的 fill。
  std::optional<std::uint32_t> text_override;
};

/// 极简 SVG 图标渲染器（只覆盖本项目图标用到的子集）：
///   - <path d="...">：M/m L/l H/h V/v C/c S/s Q/q T/t Z/z，非零环绕填充；
///   - <text>/<tspan>：按 transform + font-size 绘制文字；
///   - <g transform="translate()/scale()/matrix()/rotate()"> 与 fill/fill-opacity/stroke/stroke-width。
///
/// 不引入第三方依赖，也不做通用 SVG 解析；遇到不支持的语法会返回错误信息。
class SvgIcon {
 public:
  SvgIcon();
  ~SvgIcon();
  SvgIcon(SvgIcon&&) noexcept;
  SvgIcon& operator=(SvgIcon&&) noexcept;
  SvgIcon(const SvgIcon&) = delete;
  SvgIcon& operator=(const SvgIcon&) = delete;

  [[nodiscard]] static std::expected<SvgIcon, std::string> parse(std::string_view svg);

  [[nodiscard]] bool valid() const noexcept { return impl_ != nullptr; }
  [[nodiscard]] float width() const noexcept;
  [[nodiscard]] float height() const noexcept;

  /// 以 (center_x, center_y) 为中心、以 height_px 为高度等比绘制（逻辑像素的物理缩放已包含在坐标里）。
  void draw(Gdiplus::Graphics& g, float center_x, float center_y, float height_px,
            const IconPaint& paint = {}) const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace cw::ui
