#pragma once

#include <array>

namespace cw::core {

/// 轮盘上的功能按钮数量（抽取学号、批注、撤销、清屏、设置、一键下课）。
inline constexpr int kActionCount = 6;

/// 展开 / 收起的时长参数（毫秒）。保持纯数据，便于单元测试和统一调参。
struct UnfoldTiming {
  int item_ms = 420;  ///< 单个按钮飞行时长
  int stagger_ms = 46;  ///< 顺时针展开时相邻按钮的启动间隔
  int disc_ms = 440;  ///< 背景圆盘展开时长
  int close_ms = 330;  ///< 单个按钮飞回中心的时长
  int close_stagger_ms = 46;  ///< 逆时针收起时相邻按钮的启动间隔
  int close_disc_ms = 400;  ///< 背景圆盘收缩时长
};

/// 收起顺序（逆时针）中的名次：0 最先动，5 最后动。
/// 顺序为：顶部(0) → 左上(5) → 左下(4) → 底部(3) → 右下(2) → 右上(1)。
[[nodiscard]] int close_rank(int index);

/// 顺时针展开顺序：0,1,2,3,4,5。
[[nodiscard]] std::array<int, kActionCount> opening_order();
/// 逆时针收起顺序：0,5,4,3,2,1。
[[nodiscard]] std::array<int, kActionCount> closing_order();

[[nodiscard]] int open_delay_ms(int index, const UnfoldTiming& timing);
[[nodiscard]] int close_delay_ms(int index, const UnfoldTiming& timing);
[[nodiscard]] int total_duration_ms(bool opening, const UnfoldTiming& timing);

}  // namespace cw::core
