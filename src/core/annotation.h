#pragma once

#include <cstdint>
#include <utility>
#include <vector>

namespace cw::core {

using Rgb = std::uint32_t;  ///< 0x00RRGGBB

struct PointF {
  double x = 0.0;
  double y = 0.0;
};

struct Stroke {
  std::vector<PointF> points;
  Rgb color = 0x111827;
  double width = 4.5;
};

/// 屏幕批注文档（与窗口系统无关）。
///
/// 每次变更前都会保存一份完整快照，undo() 弹出最近一份快照。
/// 因此“撤销”既能撤回上一笔，也能恢复被“清屏”清掉的整批内容。
class AnnotationDocument {
 public:
  static constexpr std::size_t kMaxUndoDepth = 64;

  void add_stroke(Stroke stroke);
  void clear();
  [[nodiscard]] bool undo();

  [[nodiscard]] const std::vector<Stroke>& strokes() const noexcept { return strokes_; }
  [[nodiscard]] bool empty() const noexcept { return strokes_.empty(); }
  [[nodiscard]] bool can_undo() const noexcept { return !history_.empty(); }
  [[nodiscard]] std::size_t undo_depth() const noexcept { return history_.size(); }

 private:
  void push_history();

  std::vector<Stroke> strokes_;
  std::vector<std::vector<Stroke>> history_;
};

}  // namespace cw::core
