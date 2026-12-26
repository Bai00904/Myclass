#pragma once

#include <random>
#include <span>
#include <vector>

#include "core/roster.h"

namespace cw::core {

/// 一轮抽取的“临时列表”。
///
/// - population 是配置名单的副本；remaining 是尚未被抽中的临时列表；
/// - draw() 按剩余学生的权重通过 std::discrete_distribution 抽取并移除；
/// - reset()（收起悬浮球、抽取名单耗尽）会把临时列表恢复为完整名单；
/// - RNG 由调用者注入，便于单元测试复现。
class DrawSession {
 public:
  DrawSession() = default;
  explicit DrawSession(std::span<const Student> population);

  void set_population(std::span<const Student> population);
  void reset();

  [[nodiscard]] std::optional<Student> draw(std::mt19937& rng);

  [[nodiscard]] const std::vector<Student>& population() const noexcept { return population_; }
  [[nodiscard]] const std::vector<Student>& remaining() const noexcept { return remaining_; }
  [[nodiscard]] bool empty() const noexcept { return remaining_.empty(); }
  [[nodiscard]] std::size_t remaining_count() const noexcept { return remaining_.size(); }

 private:
  std::vector<Student> population_;
  std::vector<Student> remaining_;
};

}  // namespace cw::core
