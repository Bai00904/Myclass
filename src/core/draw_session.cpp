#include "core/draw_session.h"

#include <cmath>
#include <utility>

namespace cw::core {

DrawSession::DrawSession(std::span<const Student> population)
    : population_(population.begin(), population.end()), remaining_(population_) {}

void DrawSession::set_population(std::span<const Student> population) {
  population_.assign(population.begin(), population.end());
  remaining_ = population_;
}

void DrawSession::reset() {
  remaining_ = population_;
}

std::optional<Student> DrawSession::draw(std::mt19937& rng) {
  if (remaining_.empty()) {
    return std::nullopt;
  }

  std::vector<double> weights;
  weights.reserve(remaining_.size());
  bool any_positive = false;
  for (const Student& s : remaining_) {
    // Roster 已校验权重；对外部误用（NaN、负数、0）采取保守策略：
    // 非正权重视为 0，绝不被抽中；若剩余权重全为 0，则本次不抽（返回 nullopt）。
    const bool valid = std::isfinite(s.weight) && s.weight > 0.0;
    weights.push_back(valid ? s.weight : 0.0);
    any_positive = any_positive || valid;
  }
  if (!any_positive) {
    return std::nullopt;
  }

  std::discrete_distribution<std::size_t> distribution(weights.begin(), weights.end());
  const std::size_t index = distribution(rng);
  Student chosen = remaining_[index];
  remaining_.erase(remaining_.begin() + static_cast<std::ptrdiff_t>(index));
  return chosen;
}

}  // namespace cw::core
