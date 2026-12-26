#include "core/animation.h"

#include <algorithm>

namespace cw::core {

int close_rank(int index) {
  if (index <= 0) {
    return 0;
  }
  return kActionCount - index;
}

std::array<int, kActionCount> opening_order() {
  return {0, 1, 2, 3, 4, 5};
}

std::array<int, kActionCount> closing_order() {
  return {0, 5, 4, 3, 2, 1};
}

int open_delay_ms(int index, const UnfoldTiming& timing) {
  return std::clamp(index, 0, kActionCount - 1) * timing.stagger_ms;
}

int close_delay_ms(int index, const UnfoldTiming& timing) {
  return close_rank(index) * timing.close_stagger_ms;
}

int total_duration_ms(bool opening, const UnfoldTiming& timing) {
  if (opening) {
    return std::max(timing.disc_ms, (kActionCount - 1) * timing.stagger_ms + timing.item_ms);
  }
  return std::max(timing.close_disc_ms, (kActionCount - 1) * timing.close_stagger_ms + timing.close_ms);
}

}  // namespace cw::core
