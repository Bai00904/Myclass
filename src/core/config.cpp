#include "core/config.h"

#include <charconv>
#include <cmath>
#include <cstdio>

#include "core/roster.h"

namespace cw::core {
namespace {

[[nodiscard]] std::optional<std::uint32_t> parse_hex_color(std::string_view text) {
  if (text.size() == 7 && text.front() == '#') {
    text.remove_prefix(1);
  }
  if (text.size() != 6) {
    return std::nullopt;
  }
  std::uint32_t value = 0;
  const auto result = std::from_chars(text.data(), text.data() + text.size(), value, 16);
  if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
    return std::nullopt;
  }
  return value;
}

[[nodiscard]] std::optional<int> parse_int(std::string_view text) {
  int value = 0;
  const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
  if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
    return std::nullopt;
  }
  return value;
}

[[nodiscard]] std::optional<double> parse_double(std::string_view text) {
  double value = 0.0;
  const auto result = std::from_chars(text.data(), text.data() + text.size(), value,
                                      std::chars_format::general);
  if (result.ec != std::errc{} || result.ptr != text.data() + text.size() ||
      !std::isfinite(value)) {
    return std::nullopt;
  }
  return value;
}

[[nodiscard]] std::optional<bool> parse_bool(std::string_view text) {
  if (text == "true" || text == "1" || text == "yes" || text == "on") {
    return true;
  }
  if (text == "false" || text == "0" || text == "no" || text == "off") {
    return false;
  }
  return std::nullopt;
}

[[nodiscard]] std::string format_double(double value) {
  char buffer[48]{};
  const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value,
                                    std::chars_format::general);
  if (result.ec == std::errc{}) {
    return std::string(buffer, result.ptr);
  }
  return "0";
}

[[nodiscard]] std::string format_hex_color(std::uint32_t rgb) {
  char buffer[16]{};
  std::snprintf(buffer, sizeof(buffer), "#%06X", rgb & 0xFFFFFFu);
  return std::string(buffer);
}

}  // namespace

AppConfig default_config() {
  return AppConfig{};
}

ConfigParseResult parse_config(std::string_view text) {
  ConfigParseResult result;
  AppConfig& cfg = result.config;

  std::optional<int> ball_x;
  std::optional<int> ball_y;
  int line_number = 0;
  std::size_t cursor = 0;

  while (cursor <= text.size()) {
    const std::size_t end = text.find('\n', cursor);
    std::string_view line = end == std::string_view::npos
                                ? text.substr(cursor)
                                : text.substr(cursor, end - cursor);
    ++line_number;
    line = trim_view(line);
    if (!line.empty() && line.front() != '#') {
      const std::size_t eq = line.find('=');
      if (eq == std::string_view::npos) {
        result.warnings.push_back("第 " + std::to_string(line_number) + " 行缺少 '='，已忽略");
      } else {
        const std::string_view key = trim_view(line.substr(0, eq));
        const std::string_view value = trim_view(line.substr(eq + 1));
        bool handled = false;

        if (key.starts_with("palette.")) {
          const std::string_view index_text = key.substr(8);
          const auto index = parse_int(index_text);
          if (index && *index >= 0 && static_cast<std::size_t>(*index) < AppConfig::kPaletteCount) {
            handled = true;
            if (const auto color = parse_hex_color(value)) {
              cfg.palette[static_cast<std::size_t>(*index)] = *color;
            } else {
              result.warnings.push_back("第 " + std::to_string(line_number) +
                                        " 行颜色格式无效（应为 #RRGGBB），保留默认值");
            }
          }
        } else if (key.starts_with("pen.width.")) {
          const std::string_view index_text = key.substr(10);
          const auto index = parse_int(index_text);
          if (index && *index >= 0 &&
              static_cast<std::size_t>(*index) < AppConfig::kPenWidthCount) {
            handled = true;
            if (const auto width = parse_double(value); width && *width >= 0.5 && *width <= 32.0) {
              cfg.pen_widths[static_cast<std::size_t>(*index)] = *width;
            } else {
              result.warnings.push_back("第 " + std::to_string(line_number) +
                                        " 行粗细无效（应在 0.5–32 之间），保留默认值");
            }
          }
        } else if (key == "pen.color") {
          handled = true;
          if (const auto index = parse_int(value);
              index && *index >= 0 && static_cast<std::size_t>(*index) < AppConfig::kPaletteCount) {
            cfg.active_color = *index;
          } else {
            result.warnings.push_back("第 " + std::to_string(line_number) +
                                      " 行当前颜色索引无效，保留默认值");
          }
        } else if (key == "pen.width") {
          handled = true;
          if (const auto index = parse_int(value);
              index && *index >= 0 &&
              static_cast<std::size_t>(*index) < AppConfig::kPenWidthCount) {
            cfg.active_width = *index;
          } else {
            result.warnings.push_back("第 " + std::to_string(line_number) +
                                      " 行当前粗细索引无效，保留默认值");
          }
        } else if (key == "ball.x") {
          handled = true;
          if (const auto v = parse_int(value); v && *v > -1'000'000 && *v < 1'000'000) {
            ball_x = *v;
          } else {
            result.warnings.push_back("第 " + std::to_string(line_number) + " 行 ball.x 无效");
          }
        } else if (key == "ball.y") {
          handled = true;
          if (const auto v = parse_int(value); v && *v > -1'000'000 && *v < 1'000'000) {
            ball_y = *v;
          } else {
            result.warnings.push_back("第 " + std::to_string(line_number) + " 行 ball.y 无效");
          }
        } else if (key == "confirm.end_class") {
          handled = true;
          if (const auto flag = parse_bool(value)) {
            cfg.confirm_end_class = *flag;
          } else {
            result.warnings.push_back("第 " + std::to_string(line_number) +
                                      " 行 confirm.end_class 应为 true/false，保留默认值");
          }
        } else if (key == "wheel.scale") {
          handled = true;
          if (const auto scale = parse_double(value);
              scale && *scale >= AppConfig::kWheelScaleMin && *scale <= AppConfig::kWheelScaleMax) {
            cfg.wheel_scale = *scale;
          } else {
            result.warnings.push_back("第 " + std::to_string(line_number) +
                                      " 行 wheel.scale 无效（应在 0.4–1.0 之间），保留默认 0.5");
          }
        } else if (key == "update.endpoint") {
          // 旧版本遗留键：更新来源已固定为 Bai00904/Myclass 的 Releases，静默忽略。
          handled = true;
        }

        if (!handled) {
          result.warnings.push_back("第 " + std::to_string(line_number) + " 行未知配置项或索引越界：" +
                                    std::string(key));
        }
      }
    }
    if (end == std::string_view::npos) {
      break;
    }
    cursor = end + 1;
  }

  if (ball_x && ball_y) {
    cfg.ball_center = std::make_pair(*ball_x, *ball_y);
  } else if (ball_x || ball_y) {
    result.warnings.push_back("ball.x / ball.y 需成对出现，已忽略悬浮球位置");
  }

  return result;
}

std::string serialize_config(const AppConfig& config) {
  std::string out;
  out += "# ClassWheel 配置文件（UTF-8）。可手工编辑；删除后下次启动恢复默认值。\n";
  out += "# palette.N 为调色盘六个色块，顺序：黑、白、红、黄、绿、蓝（#RRGGBB）。\n";
  for (std::size_t i = 0; i < AppConfig::kPaletteCount; ++i) {
    out += "palette." + std::to_string(i) + "=" + format_hex_color(config.palette[i]) + "\n";
  }
  out += "# 三档笔迹粗细（96 DPI 下的逻辑像素）：细、中、粗。\n";
  for (std::size_t i = 0; i < AppConfig::kPenWidthCount; ++i) {
    out += "pen.width." + std::to_string(i) + "=" + format_double(config.pen_widths[i]) + "\n";
  }
  out += "# 当前选中的颜色 / 粗细（从 0 开始）。\n";
  out += "pen.color=" + std::to_string(config.active_color) + "\n";
  out += "pen.width=" + std::to_string(config.active_width) + "\n";
  out += "# 悬浮球中心（虚拟桌面的物理像素坐标）。\n";
  if (config.ball_center) {
    out += "ball.x=" + std::to_string(config.ball_center->first) + "\n";
    out += "ball.y=" + std::to_string(config.ball_center->second) + "\n";
  }
  out += "# 执行“一键下课”前是否弹出确认（true/false）。\n";
  out += config.confirm_end_class ? "confirm.end_class=true\n" : "confirm.end_class=false\n";
  out += "# 悬浮球与轮盘大小（0.4–1.0；1.0 = 原始完整尺寸，默认 0.5 = 一半）。\n";
  out += "wheel.scale=" + format_double(config.wheel_scale) + "\n";
  out += "# 更新来源固定为 https://github.com/Bai00904/Myclass/releases，无需配置。\n";
  return out;
}

}  // namespace cw::core
