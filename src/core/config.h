#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cw::core {

struct AppConfig {
  static constexpr std::size_t kPaletteCount = 6;
  static constexpr std::size_t kPenWidthCount = 3;

  /// 六色调色盘：黑、白、红、黄、绿、蓝（0xRRGGBB）。
  std::array<std::uint32_t, kPaletteCount> palette{0x111827u, 0xFFFFFFu, 0xEF4444u,
                                                   0xFACC15u, 0x22C55Eu, 0x3B82F6u};
  /// 三档笔迹粗细（96 DPI 下的逻辑像素）。
  std::array<double, kPenWidthCount> pen_widths{2.5, 4.5, 7.0};

  /// 悬浮球中心在虚拟桌面中的物理像素坐标；nullopt 表示首次启动，使用默认位置。
  std::optional<std::pair<int, int>> ball_center;

  bool confirm_end_class = true;  ///< 执行“一键下课”前是否二次确认。

  /// 悬浮球与轮盘大小比例（1.0 = 原始完整尺寸，默认 0.5 = 原始尺寸的一半）。
  /// 取值范围 [0.4, 1.0]；由设置窗口的滑块写入。
  static constexpr double kWheelScaleMin = 0.4;
  static constexpr double kWheelScaleMax = 1.0;
  static constexpr double kWheelScaleDefault = 0.5;
  double wheel_scale = kWheelScaleDefault;

  int active_color = 0;
  int active_width = 1;

  bool operator==(const AppConfig&) const = default;
};

[[nodiscard]] AppConfig default_config();

struct ConfigParseResult {
  AppConfig config;
  std::vector<std::string> warnings;
};

/// 容错解析：无法识别的单个配置项回退默认值并记录 warning，不影响其它项。
[[nodiscard]] ConfigParseResult parse_config(std::string_view text);

/// 稳定、带注释的 INI 风格序列化（不含运行时注册表自启动状态）。
[[nodiscard]] std::string serialize_config(const AppConfig& config);

}  // namespace cw::core
