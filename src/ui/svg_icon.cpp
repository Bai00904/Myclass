#include "ui/svg_icon.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "platform/win32/win_util.h"
#include "ui/draw_util.h"

namespace cw::ui {
namespace {

[[nodiscard]] std::string trim_copy_or_empty(std::string_view text) {
  const auto first = text.find_first_not_of(" \t\r\n");
  if (first == std::string_view::npos) {
    return {};
  }
  const auto last = text.find_last_not_of(" \t\r\n");
  return std::string(text.substr(first, last - first + 1));
}

struct Affine {
  float m11 = 1.0f;
  float m12 = 0.0f;
  float m21 = 0.0f;
  float m22 = 1.0f;
  float dx = 0.0f;
  float dy = 0.0f;
};

[[nodiscard]] Affine multiply_affine(const Affine& outer, const Affine& inner) {
  Affine out;
  out.m11 = outer.m11 * inner.m11 + outer.m21 * inner.m12;
  out.m12 = outer.m12 * inner.m11 + outer.m22 * inner.m12;
  out.m21 = outer.m11 * inner.m21 + outer.m21 * inner.m22;
  out.m22 = outer.m12 * inner.m21 + outer.m22 * inner.m22;
  out.dx = outer.m11 * inner.dx + outer.m21 * inner.dy + outer.dx;
  out.dy = outer.m12 * inner.dx + outer.m22 * inner.dy + outer.dy;
  return out;
}

[[nodiscard]] bool parse_numbers(std::string_view text, std::vector<double>& out) {
  std::size_t i = 0;
  while (i < text.size()) {
    while (i < text.size() && (text[i] == ',' || text[i] == ' ' || text[i] == '\t' ||
                               text[i] == '\r' || text[i] == '\n')) {
      ++i;
    }
    if (i >= text.size()) {
      break;
    }
    double value = 0.0;
    const auto result = std::from_chars(text.data() + i, text.data() + text.size(), value,
                                        std::chars_format::general);
    if (result.ec != std::errc{} || result.ptr == text.data() + i) {
      return false;
    }
    out.push_back(value);
    i = static_cast<std::size_t>(result.ptr - text.data());
  }
  return true;
}

[[nodiscard]] std::optional<Affine> parse_transform(std::string_view text) {
  Affine result;
  std::size_t i = 0;
  while (i < text.size()) {
    while (i < text.size() &&
           (std::isspace(static_cast<unsigned char>(text[i])) || text[i] == ',')) {
      ++i;
    }
    if (i >= text.size()) {
      break;
    }
    const std::size_t name_start = i;
    while (i < text.size() && std::isalpha(static_cast<unsigned char>(text[i]))) {
      ++i;
    }
    const std::string_view name = text.substr(name_start, i - name_start);
    while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i]))) {
      ++i;
    }
    if (i >= text.size() || text[i] != '(') {
      return std::nullopt;
    }
    ++i;
    const std::size_t close = text.find(')', i);
    if (close == std::string_view::npos) {
      return std::nullopt;
    }
    std::vector<double> args;
    if (!parse_numbers(text.substr(i, close - i), args)) {
      return std::nullopt;
    }
    i = close + 1;

    Affine current;
    if (name == "translate" && !args.empty()) {
      current.dx = static_cast<float>(args[0]);
      current.dy = static_cast<float>(args.size() > 1 ? args[1] : 0.0);
    } else if (name == "scale" && !args.empty()) {
      current.m11 = static_cast<float>(args[0]);
      current.m22 = static_cast<float>(args.size() > 1 ? args[1] : args[0]);
    } else if (name == "matrix" && args.size() == 6) {
      current.m11 = static_cast<float>(args[0]);
      current.m12 = static_cast<float>(args[1]);
      current.m21 = static_cast<float>(args[2]);
      current.m22 = static_cast<float>(args[3]);
      current.dx = static_cast<float>(args[4]);
      current.dy = static_cast<float>(args[5]);
    } else if (name == "rotate" && !args.empty()) {
      const double radians = args[0] * 3.14159265358979323846 / 180.0;
      const float c = static_cast<float>(std::cos(radians));
      const float s = static_cast<float>(std::sin(radians));
      current.m11 = c;
      current.m12 = s;
      current.m21 = -s;
      current.m22 = c;
      if (args.size() >= 3) {
        const float cx = static_cast<float>(args[1]);
        const float cy = static_cast<float>(args[2]);
        Affine to_origin;
        to_origin.dx = -cx;
        to_origin.dy = -cy;
        Affine back;
        back.dx = cx;
        back.dy = cy;
        current = multiply_affine(back, multiply_affine(current, to_origin));
      }
    } else {
      return std::nullopt;
    }
    // SVG 的 transform 列表：左侧先生效的坐标系变换 = 先应用右侧，故 result = result ∘ current。
    result = multiply_affine(result, current);
  }
  return result;
}

[[nodiscard]] std::string_view get_attr(std::string_view tag, std::string_view name) {
  std::size_t cursor = 0;
  while (cursor < tag.size()) {
    const std::size_t pos = tag.find(name, cursor);
    if (pos == std::string_view::npos) {
      return {};
    }
    cursor = pos + name.size();
    if (pos > 0 && !std::isspace(static_cast<unsigned char>(tag[pos - 1]))) {
      continue;
    }
    std::size_t i = cursor;
    while (i < tag.size() && std::isspace(static_cast<unsigned char>(tag[i]))) {
      ++i;
    }
    if (i >= tag.size() || tag[i] != '=') {
      continue;
    }
    ++i;
    while (i < tag.size() && std::isspace(static_cast<unsigned char>(tag[i]))) {
      ++i;
    }
    if (i >= tag.size() || (tag[i] != '"' && tag[i] != '\'')) {
      return {};
    }
    const char quote = tag[i++];
    const std::size_t start = i;
    const std::size_t end = tag.find(quote, start);
    if (end == std::string_view::npos) {
      return {};
    }
    return tag.substr(start, end - start);
  }
  return {};
}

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

[[nodiscard]] float parse_float_or(std::string_view text, float fallback) {
  double value = 0.0;
  const auto result = std::from_chars(text.data(), text.data() + text.size(), value,
                                      std::chars_format::general);
  if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
    return fallback;
  }
  return static_cast<float>(value);
}

[[nodiscard]] float parse_opacity(std::string_view text, float fallback) {
  if (text.empty()) {
    return fallback;
  }
  return std::clamp(parse_float_or(text, fallback), 0.0f, 1.0f);
}

class PathCursor {
 public:
  explicit PathCursor(std::string_view text) : text_(text) {}

  void skip() {
    while (i_ < text_.size() &&
           (text_[i_] == ',' || std::isspace(static_cast<unsigned char>(text_[i_])))) {
      ++i_;
    }
  }
  [[nodiscard]] bool eof() {
    skip();
    return i_ >= text_.size();
  }
  [[nodiscard]] bool peek(char& out) {
    skip();
    if (i_ >= text_.size()) {
      return false;
    }
    out = text_[i_];
    return true;
  }
  [[nodiscard]] bool read_command(char& out) {
    skip();
    if (i_ < text_.size() && std::isalpha(static_cast<unsigned char>(text_[i_]))) {
      out = text_[i_++];
      return true;
    }
    return false;
  }
  [[nodiscard]] bool read_number(double& out) {
    skip();
    if (i_ >= text_.size()) {
      return false;
    }
    const auto result = std::from_chars(text_.data() + i_, text_.data() + text_.size(), out,
                                        std::chars_format::general);
    if (result.ec != std::errc{} || result.ptr == text_.data() + i_) {
      return false;
    }
    i_ = static_cast<std::size_t>(result.ptr - text_.data());
    return true;
  }
  [[nodiscard]] bool read_doubles(double* values, std::size_t count) {
    for (std::size_t k = 0; k < count; ++k) {
      if (!read_number(values[k])) {
        return false;
      }
    }
    return true;
  }

 private:
  std::string_view text_;
  std::size_t i_ = 0;
};

/// 把 SVG path d 属性转成 GDI+ GraphicsPath（坐标保持 SVG 局部坐标，变换在绘制时应用）。
[[nodiscard]] bool build_path(std::string_view d, Gdiplus::GraphicsPath& path, std::string& error) {
  PathCursor cursor(d);
  char command = 0;
  char previous = 0;
  double cx = 0.0;
  double cy = 0.0;
  double start_x = 0.0;
  double start_y = 0.0;
  double last_c2x = 0.0;
  double last_c2y = 0.0;
  double last_qx = 0.0;
  double last_qy = 0.0;
  bool figure_open = false;

  const auto ensure_figure = [&] {
    if (!figure_open) {
      path.StartFigure();
      figure_open = true;
      start_x = cx;
      start_y = cy;
    }
  };
  const auto to_point = [](double x, double y) {
    return Gdiplus::PointF(static_cast<float>(x), static_cast<float>(y));
  };

  for (;;) {
    char look = 0;
    if (!cursor.peek(look)) {
      break;
    }
    if (std::isalpha(static_cast<unsigned char>(look))) {
      (void)cursor.read_command(command);
    } else if (command == 0) {
      error = "路径中的数字缺少命令";
      return false;
    }

    const bool relative = std::islower(static_cast<unsigned char>(command)) != 0;
    const char upper = static_cast<char>(std::toupper(static_cast<unsigned char>(command)));

    switch (upper) {
      case 'M': {
        double x = 0.0;
        double y = 0.0;
        if (!cursor.read_doubles(&x, 1) || !cursor.read_number(y)) {
          error = "M 缺少坐标";
          return false;
        }
        if (relative) {
          x += cx;
          y += cy;
        }
        path.StartFigure();
        cx = x;
        cy = y;
        start_x = x;
        start_y = y;
        figure_open = true;
        previous = 'M';
        // 同一 M 命令后续成对数字视为 L。
        command = relative ? 'l' : 'L';
        break;
      }
      case 'L': {
        double x = 0.0;
        double y = 0.0;
        if (!cursor.read_doubles(&x, 1) || !cursor.read_number(y)) {
          error = "L 缺少坐标";
          return false;
        }
        if (relative) {
          x += cx;
          y += cy;
        }
        ensure_figure();
        path.AddLine(to_point(cx, cy), to_point(x, y));
        cx = x;
        cy = y;
        previous = 'L';
        break;
      }
      case 'H': {
        double x = 0.0;
        if (!cursor.read_number(x)) {
          error = "H 缺少坐标";
          return false;
        }
        if (relative) {
          x += cx;
        }
        ensure_figure();
        path.AddLine(to_point(cx, cy), to_point(x, cy));
        cx = x;
        previous = 'H';
        break;
      }
      case 'V': {
        double y = 0.0;
        if (!cursor.read_number(y)) {
          error = "V 缺少坐标";
          return false;
        }
        if (relative) {
          y += cy;
        }
        ensure_figure();
        path.AddLine(to_point(cx, cy), to_point(cx, y));
        cy = y;
        previous = 'V';
        break;
      }
      case 'C':
      case 'S': {
        double values[6]{};
        const std::size_t count = upper == 'C' ? 6 : 4;
        if (!cursor.read_doubles(values, count)) {
          error = "C/S 缺少坐标";
          return false;
        }
        double c1x = 0.0;
        double c1y = 0.0;
        double c2x = 0.0;
        double c2y = 0.0;
        double ex = 0.0;
        double ey = 0.0;
        if (upper == 'C') {
          c1x = values[0];
          c1y = values[1];
          c2x = values[2];
          c2y = values[3];
          ex = values[4];
          ey = values[5];
        } else {
          c2x = values[0];
          c2y = values[1];
          ex = values[2];
          ey = values[3];
          if (previous == 'C' || previous == 'S') {
            c1x = 2.0 * cx - last_c2x;
            c1y = 2.0 * cy - last_c2y;
          } else {
            c1x = cx;
            c1y = cy;
          }
        }
        if (relative) {
          c1x += cx;
          c1y += cy;
          c2x += cx;
          c2y += cy;
          ex += cx;
          ey += cy;
        }
        ensure_figure();
        path.AddBezier(to_point(cx, cy), to_point(c1x, c1y), to_point(c2x, c2y),
                       to_point(ex, ey));
        last_c2x = c2x;
        last_c2y = c2y;
        cx = ex;
        cy = ey;
        previous = upper;
        break;
      }
      case 'Q':
      case 'T': {
        double values[4]{};
        const std::size_t count = upper == 'Q' ? 4 : 2;
        if (!cursor.read_doubles(values, count)) {
          error = "Q/T 缺少坐标";
          return false;
        }
        double qx = 0.0;
        double qy = 0.0;
        double ex = 0.0;
        double ey = 0.0;
        if (upper == 'Q') {
          qx = values[0];
          qy = values[1];
          ex = values[2];
          ey = values[3];
        } else {
          ex = values[0];
          ey = values[1];
          if (previous == 'Q' || previous == 'T') {
            qx = 2.0 * cx - last_qx;
            qy = 2.0 * cy - last_qy;
          } else {
            qx = cx;
            qy = cy;
          }
        }
        if (relative) {
          qx += cx;
          qy += cy;
          ex += cx;
          ey += cy;
        }
        const double c1x = cx + (2.0 / 3.0) * (qx - cx);
        const double c1y = cy + (2.0 / 3.0) * (qy - cy);
        const double c2x = ex + (2.0 / 3.0) * (qx - ex);
        const double c2y = ey + (2.0 / 3.0) * (qy - ey);
        ensure_figure();
        path.AddBezier(to_point(cx, cy), to_point(c1x, c1y), to_point(c2x, c2y),
                       to_point(ex, ey));
        last_qx = qx;
        last_qy = qy;
        cx = ex;
        cy = ey;
        previous = upper;
        break;
      }
      case 'Z': {
        if (figure_open) {
          path.CloseFigure();
          cx = start_x;
          cy = start_y;
          figure_open = false;
        }
        previous = 'Z';
        command = 0;
        break;
      }
      default:
        error = std::string("不支持的路径命令：") + command;
        return false;
    }
  }
  return true;
}

struct Shape {
  std::unique_ptr<Gdiplus::GraphicsPath> path;
  Affine transform;
  bool has_fill = false;
  float fill_opacity = 1.0f;
  std::uint32_t fill_color = 0;
  bool has_stroke = false;
  float stroke_opacity = 1.0f;
  std::uint32_t stroke_color = 0;
  float stroke_width = 1.0f;
};

struct TextItem {
  std::wstring text;
  Affine transform;
  float font_size = 12.0f;
  float fill_opacity = 1.0f;
  std::uint32_t fill_color = 0;
};

}  // namespace

struct SvgIcon::Impl {
  float width = 0.0f;
  float height = 0.0f;
  std::vector<Shape> shapes;
  std::vector<TextItem> texts;
};

SvgIcon::SvgIcon() = default;
SvgIcon::~SvgIcon() = default;
SvgIcon::SvgIcon(SvgIcon&&) noexcept = default;
SvgIcon& SvgIcon::operator=(SvgIcon&&) noexcept = default;

float SvgIcon::width() const noexcept {
  return impl_ ? impl_->width : 0.0f;
}

float SvgIcon::height() const noexcept {
  return impl_ ? impl_->height : 0.0f;
}

struct StyleState {
  bool fill_none = false;
  std::uint32_t fill = 0;
  float fill_opacity = 1.0f;
  bool stroke_none = true;
  std::uint32_t stroke = 0;
  float stroke_opacity = 1.0f;
  float stroke_width = 1.0f;
};

std::expected<SvgIcon, std::string> SvgIcon::parse(std::string_view svg) {
  auto impl = std::make_unique<Impl>();
  std::vector<Affine> stack;
  std::vector<StyleState> styles;
  stack.push_back(Affine{});
  styles.push_back(StyleState{});

  std::size_t pos = 0;
  while (true) {
    const std::size_t open = svg.find('<', pos);
    if (open == std::string_view::npos) {
      break;
    }
    if (svg.substr(open, 4) == "<!--") {
      const std::size_t end = svg.find("-->", open + 4);
      if (end == std::string_view::npos) {
        break;
      }
      pos = end + 3;
      continue;
    }
    if (open + 1 < svg.size() && (svg[open + 1] == '?' || svg[open + 1] == '!')) {
      const std::size_t end = svg.find('>', open + 2);
      if (end == std::string_view::npos) {
        break;
      }
      pos = end + 1;
      continue;
    }

    std::size_t end = open + 1;
    char quote = 0;
    for (; end < svg.size(); ++end) {
      const char ch = svg[end];
      if (quote != 0) {
        if (ch == quote) {
          quote = 0;
        }
      } else if (ch == '"' || ch == '\'') {
        quote = ch;
      } else if (ch == '>') {
        break;
      }
    }
    if (end >= svg.size()) {
      break;
    }

    std::string_view inner = svg.substr(open + 1, end - open - 1);
    pos = end + 1;
    if (inner.empty()) {
      continue;
    }
    const bool closing = inner.front() == '/';
    if (closing) {
      inner.remove_prefix(1);
    }
    while (!inner.empty() && std::isspace(static_cast<unsigned char>(inner.back()))) {
      inner.remove_suffix(1);
    }
    bool self_closing = false;
    if (!inner.empty() && inner.back() == '/') {
      self_closing = true;
      inner.remove_suffix(1);
    }
    std::size_t name_end = 0;
    while (name_end < inner.size() &&
           !std::isspace(static_cast<unsigned char>(inner[name_end]))) {
      ++name_end;
    }
    const std::string_view name = inner.substr(0, name_end);
    const std::string_view attrs = inner.substr(name_end);

    if (closing) {
      if (name == "g" && stack.size() > 1) {
        stack.pop_back();
        if (styles.size() > 1) styles.pop_back();
      }
      continue;
    }

    if (name == "svg") {
      std::vector<double> box;
      const std::string_view view_box = get_attr(attrs, "viewBox");
      if (!view_box.empty() && !parse_numbers(view_box, box)) {
        return std::unexpected(std::string("viewBox 无法解析"));
      }
      const float attr_w = parse_float_or(get_attr(attrs, "width"), 0.0f);
      const float attr_h = parse_float_or(get_attr(attrs, "height"), 0.0f);
      impl->width = attr_w > 0.0f ? attr_w : (box.size() == 4 ? static_cast<float>(box[2]) : 0.0f);
      impl->height = attr_h > 0.0f ? attr_h : (box.size() == 4 ? static_cast<float>(box[3]) : 0.0f);
      if (impl->width <= 0.0f || impl->height <= 0.0f) {
        return std::unexpected(std::string("SVG 缺少有效的 width/height/viewBox"));
      }
    } else if (name == "g") {
      Affine transform;
      const std::string_view transform_text = get_attr(attrs, "transform");
      if (!transform_text.empty()) {
        const auto parsed = parse_transform(transform_text);
        if (!parsed) {
          return std::unexpected(std::string("无法解析 <g> 的 transform"));
        }
        transform = *parsed;
      }
      stack.push_back(multiply_affine(stack.back(), transform));

      // SVG 的 fill / stroke 等呈现属性可以从 <g> 继承（本项目的“撤销”“清屏”图标就是这种写法）。
      StyleState style = styles.back();
      const std::string_view fill_attr = get_attr(attrs, "fill");
      if (!fill_attr.empty()) {
        if (fill_attr == "none") {
          style.fill_none = true;
        } else {
          const auto color = parse_hex_color(fill_attr);
          if (!color) {
            return std::unexpected(std::string("不支持的 <g> fill 颜色：") + std::string(fill_attr));
          }
          style.fill_none = false;
          style.fill = *color;
        }
      }
      if (const std::string_view opacity_attr = get_attr(attrs, "fill-opacity");
          !opacity_attr.empty()) {
        style.fill_opacity = parse_opacity(opacity_attr, style.fill_opacity);
      }
      const std::string_view stroke_attr = get_attr(attrs, "stroke");
      if (!stroke_attr.empty()) {
        if (stroke_attr == "none") {
          style.stroke_none = true;
        } else {
          const auto color = parse_hex_color(stroke_attr);
          if (!color) {
            return std::unexpected(std::string("不支持的 <g> stroke 颜色：") +
                                   std::string(stroke_attr));
          }
          style.stroke_none = false;
          style.stroke = *color;
        }
      }
      if (const std::string_view opacity_attr = get_attr(attrs, "stroke-opacity");
          !opacity_attr.empty()) {
        style.stroke_opacity = parse_opacity(opacity_attr, style.stroke_opacity);
      }
      if (const std::string_view width_attr = get_attr(attrs, "stroke-width");
          !width_attr.empty()) {
        style.stroke_width = parse_float_or(width_attr, style.stroke_width);
      }
      styles.push_back(style);
      if (self_closing) {
        stack.pop_back();
        styles.pop_back();
      }
    } else if (name == "path") {
      const std::string_view d = get_attr(attrs, "d");
      if (d.empty()) {
        continue;
      }
      auto path = std::make_unique<Gdiplus::GraphicsPath>(Gdiplus::FillModeWinding);
      std::string error;
      if (!build_path(d, *path, error)) {
        return std::unexpected("path 解析失败：" + error);
      }
      Shape shape;
      shape.path = std::move(path);
      shape.transform = stack.back();

      const StyleState& inherited = styles.back();
      bool fill_none = inherited.fill_none;
      shape.fill_color = inherited.fill;
      shape.fill_opacity = inherited.fill_opacity;
      const std::string_view fill = get_attr(attrs, "fill");
      if (!fill.empty()) {
        if (fill == "none") {
          fill_none = true;
        } else {
          const auto color = parse_hex_color(fill);
          if (!color) {
            return std::unexpected(std::string("不支持的 fill 颜色：") + std::string(fill));
          }
          fill_none = false;
          shape.fill_color = *color;
        }
      }
      const std::string_view fill_opacity_attr = get_attr(attrs, "fill-opacity");
      if (!fill_opacity_attr.empty()) {
        shape.fill_opacity = parse_opacity(fill_opacity_attr, shape.fill_opacity);
      }
      shape.has_fill = !fill_none;

      shape.has_stroke = !inherited.stroke_none;
      shape.stroke_color = inherited.stroke;
      shape.stroke_opacity = inherited.stroke_opacity;
      shape.stroke_width = inherited.stroke_width;
      const std::string_view stroke = get_attr(attrs, "stroke");
      if (!stroke.empty()) {
        if (stroke == "none") {
          shape.has_stroke = false;
        } else {
          const auto color = parse_hex_color(stroke);
          if (!color) {
            return std::unexpected(std::string("不支持的 stroke 颜色：") + std::string(stroke));
          }
          shape.has_stroke = true;
          shape.stroke_color = *color;
        }
      }
      if (const std::string_view opacity_attr = get_attr(attrs, "stroke-opacity");
          !opacity_attr.empty()) {
        shape.stroke_opacity = parse_opacity(opacity_attr, shape.stroke_opacity);
      }
      if (const std::string_view width_attr = get_attr(attrs, "stroke-width");
          !width_attr.empty()) {
        shape.stroke_width = parse_float_or(width_attr, shape.stroke_width);
      }
      impl->shapes.push_back(std::move(shape));
      // <path/> 不会包裹内容；即使未自闭合也直接忽略其后的换行。
    } else if (name == "text") {
      const std::string_view closing_tag = "</text>";
      const std::size_t close = svg.find(closing_tag, pos);
      if (close == std::string_view::npos) {
        return std::unexpected(std::string("<text> 缺少结束标签"));
      }
      const std::string_view content = svg.substr(pos, close - pos);
      std::string combined;
      std::size_t cursor = 0;
      while (true) {
        const std::size_t gt = content.find('>', cursor);
        if (gt == std::string_view::npos) {
          break;
        }
        const std::size_t lt = content.find('<', gt + 1);
        if (lt == std::string_view::npos) {
          break;
        }
        const std::string_view chunk = content.substr(gt + 1, lt - gt - 1);
        const std::string trimmed = trim_copy_or_empty(chunk);
        if (!trimmed.empty()) {
          combined += trimmed;
        }
        cursor = lt + 1;
      }
      if (combined.empty()) {
        const std::string trimmed = trim_copy_or_empty(content);
        if (trimmed.find('<') == std::string::npos) {
          combined = trimmed;
        }
      }
      pos = close + closing_tag.size();
      if (combined.empty()) {
        continue;
      }
      TextItem item;
      item.text = platform::widen(combined);
      item.fill_color = styles.back().fill;
      item.fill_opacity = styles.back().fill_opacity;
      item.font_size = parse_float_or(get_attr(attrs, "font-size"), 12.0f);
      const std::string_view fill_opacity_attr = get_attr(attrs, "fill-opacity");
      if (!fill_opacity_attr.empty()) {
        item.fill_opacity = parse_opacity(fill_opacity_attr, item.fill_opacity);
      }
      const std::string_view fill = get_attr(attrs, "fill");
      if (!fill.empty()) {
        const auto color = parse_hex_color(fill);
        if (!color) {
          return std::unexpected(std::string("不支持的文本颜色：") + std::string(fill));
        }
        item.fill_color = *color;
      }
      Affine local;
      const std::string_view transform = get_attr(attrs, "transform");
      if (!transform.empty()) {
        const auto parsed = parse_transform(transform);
        if (!parsed) {
          return std::unexpected(std::string("无法解析 <text> 的 transform"));
        }
        local = *parsed;
      }
      item.transform = multiply_affine(stack.back(), local);
      impl->texts.push_back(std::move(item));
    }
  }

  if (impl->width <= 0.0f || impl->height <= 0.0f) {
    return std::unexpected(std::string("没有找到 <svg> 根元素"));
  }
  SvgIcon icon;
  icon.impl_ = std::move(impl);
  return icon;
}

void SvgIcon::draw(Gdiplus::Graphics& g, float center_x, float center_y, float height_px,
                   const IconPaint& paint) const {
  if (!impl_ || height_px <= 0.0f) {
    return;
  }
  const float scale = height_px / impl_->height;
  const float width_px = impl_->width * scale;
  const Affine destination{scale, 0.0f, 0.0f, scale, center_x - width_px * 0.5f,
                           center_y - height_px * 0.5f};
  const Gdiplus::GraphicsState saved = g.Save();

  for (const Shape& shape : impl_->shapes) {
    const Affine m = multiply_affine(destination, shape.transform);
    Gdiplus::Matrix matrix(m.m11, m.m12, m.m21, m.m22, m.dx, m.dy);
    g.SetTransform(&matrix);
    if (shape.has_fill) {
      const int alpha = std::clamp(
          static_cast<int>(std::lround(shape.fill_opacity * paint.alpha_scale * 255.0f)), 0, 255);
      if (alpha > 0) {
        const std::uint32_t rgb = paint.fill_override ? *paint.fill_override : shape.fill_color;
        Gdiplus::SolidBrush brush(argb(alpha, rgb));
        g.FillPath(&brush, shape.path.get());
      }
    }
    if (shape.has_stroke) {
      const int alpha = std::clamp(
          static_cast<int>(std::lround(shape.stroke_opacity * paint.alpha_scale * 255.0f)), 0, 255);
      if (alpha > 0) {
        const std::uint32_t rgb = paint.stroke_override ? *paint.stroke_override : shape.stroke_color;
        Gdiplus::Pen pen(argb(alpha, rgb), shape.stroke_width);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        g.DrawPath(&pen, shape.path.get());
      }
    }
  }

  // 文本用像素坐标直接绘制（不受上面的 SVG 矩阵影响）。
  Gdiplus::Matrix identity;
  g.SetTransform(&identity);
  for (const TextItem& item : impl_->texts) {
    const Affine m = multiply_affine(destination, item.transform);
    const float pixel_size = item.font_size * m.m11;
    const int alpha = std::clamp(
        static_cast<int>(std::lround(item.fill_opacity * paint.alpha_scale * 255.0f)), 0, 255);
    if (alpha <= 0 || pixel_size <= 0.5f) {
      continue;
    }
    const Gdiplus::Font* cached = cached_text_font(pixel_size, Gdiplus::FontStyleRegular);
    if (cached == nullptr || cached->GetLastStatus() != Gdiplus::Ok) {
      Gdiplus::Font fallback(L"Segoe UI", pixel_size, Gdiplus::FontStyleRegular,
                             Gdiplus::UnitPixel);
      Gdiplus::SolidBrush brush(argb(alpha, paint.text_override ? *paint.text_override : item.fill_color));
      Gdiplus::StringFormat format(Gdiplus::StringFormat::GenericTypographic());
      format.SetAlignment(Gdiplus::StringAlignmentNear);
      format.SetLineAlignment(Gdiplus::StringAlignmentCenter);
      format.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
      const float glyph_center_y = m.dy - pixel_size * 0.36f;
      g.DrawString(item.text.c_str(), static_cast<INT>(item.text.size()), &fallback,
                   Gdiplus::RectF(m.dx, glyph_center_y - pixel_size * 2.0f, 800.0f, pixel_size * 4.0f),
                   &format, &brush);
    } else {
      Gdiplus::SolidBrush brush(argb(alpha, paint.text_override ? *paint.text_override : item.fill_color));
      Gdiplus::StringFormat format(Gdiplus::StringFormat::GenericTypographic());
      format.SetAlignment(Gdiplus::StringAlignmentNear);
      format.SetLineAlignment(Gdiplus::StringAlignmentCenter);
      format.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
      const float glyph_center_y = m.dy - pixel_size * 0.36f;
      g.DrawString(item.text.c_str(), static_cast<INT>(item.text.size()), cached,
                   Gdiplus::RectF(m.dx, glyph_center_y - pixel_size * 2.0f, 800.0f, pixel_size * 4.0f),
                   &format, &brush);
    }
  }

  g.Restore(saved);
}

}  // namespace cw::ui
