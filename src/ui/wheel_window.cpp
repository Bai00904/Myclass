#include "ui/wheel_window.h"

#include <windowsx.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/animation.h"
#include "core/easing.h"
#include "cw_assets.h"
#include "platform/app_messages.h"
#include "platform/logging.h"
#include "platform/win32/win_util.h"
#include "ui/draw_util.h"
#include "ui/layered_canvas.h"
#include "ui/svg_icon.h"
#include "ui/theme.h"

namespace cw::ui {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr UINT_PTR kTimerId = 1;
constexpr UINT kFrameIntervalMs = 15;

constexpr int kRollTotalMs = 2600;
constexpr int kHighlightMs = 600;

constexpr std::array<std::wstring_view, core::kActionCount> kActionLabels{
    L"抽取学号", L"批注", L"撤销", L"清屏", L"设置", L"一键下课"};

// 图标高度以完整尺寸（wheel_scale = 1.0）为基准，绘制时乘以当前大小比例。
constexpr std::array<float, core::kActionCount> kIconHeights{30.0f, 27.0f, 28.0f,
                                                              23.0f, 32.0f, 28.0f};

constexpr std::array<double, core::kActionCount> kActionAngleDeg{
    -90.0, -30.0, 30.0, 90.0, 150.0, 210.0};

[[nodiscard]] SvgIcon load_icon(std::string_view svg, const char* name) {
  auto parsed = SvgIcon::parse(svg);
  if (!parsed) {
    platform::log_error(std::string("WheelWindow: 图标解析失败 ") + name + "：" + parsed.error());
    return SvgIcon{};
  }
  return std::move(*parsed);
}

}  // namespace

struct WheelWindow::Impl {
  enum class Phase { Collapsed, Expanding, Expanded, Collapsing };

  enum class HitKind { None, Background, Ball, Center, Action, Swatch, Width };

  struct Hit {
    HitKind kind = HitKind::None;
    int index = -1;

    friend bool operator==(const Hit&, const Hit&) = default;
  };

  struct RollState {
    bool active = false;
    bool settled = false;
    std::uint64_t started_ms = 0;
    std::uint64_t settled_ms = 0;
    std::vector<int> switch_times_ms;
    std::size_t next_switch = 0;
    core::Student candidate;
    core::Student result;
  };

  Impl(WheelWindow* owner_window, HINSTANCE instance_handle, core::AppConfig& configuration,
       core::DrawSession& draw_session, std::mt19937& generator, Callbacks callback_set)
      : owner(owner_window),
        instance(instance_handle),
        config(configuration),
        session(draw_session),
        rng(generator),
        callbacks(std::move(callback_set)) {
    action_icons.reserve(core::kActionCount);
    action_icons.push_back(load_icon(cw::assets::kDrawSvg, "draw.svg"));
    action_icons.push_back(load_icon(cw::assets::kAnnotateSvg, "annotate.svg"));
    action_icons.push_back(load_icon(cw::assets::kUndoSvg, "undo.svg"));
    action_icons.push_back(load_icon(cw::assets::kClearSvg, "clear.svg"));
    action_icons.push_back(load_icon(cw::assets::kSettingsSvg, "settings.svg"));
    action_icons.push_back(load_icon(cw::assets::kLeaveSvg, "leave.svg"));
    ball_icon = load_icon(cw::assets::kBallSvg, "ball.svg");
    back_icon = load_icon(cw::assets::kBackSvg, "back.svg");
    show_settings_message = RegisterWindowMessageW(platform::kShowSettingsMessageName);
    taskbar_created_message = RegisterWindowMessageW(L"TaskbarCreated");
  }

  // ---------------------------------------------------------------------
  // 生命周期与窗口过程
  // ---------------------------------------------------------------------
  static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* self = reinterpret_cast<WheelWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
      const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lparam);
      self = reinterpret_cast<WheelWindow*>(create->lpCreateParams);
      SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
      if (self != nullptr && self->impl_) {
        self->impl_->hwnd = window;
      }
    }
    if (self != nullptr && self->impl_) {
      return self->impl_->handle_message(message, wparam, lparam);
    }
    return DefWindowProcW(window, message, wparam, lparam);
  }

  [[nodiscard]] bool create() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &Impl::window_proc;
    wc.hInstance = instance;
    wc.lpszClassName = platform::kWheelWindowClass;
    RegisterClassExW(&wc);

    hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                           platform::kWheelWindowClass, L"ClassWheel", WS_POPUP, 0, 0, 1, 1,
                           nullptr, nullptr, instance, owner);
    if (hwnd == nullptr) {
      platform::log_error("WheelWindow: CreateWindowExW 失败");
      return false;
    }

    dpi = platform::dpi_scale_for_window(hwnd);
    width_px = static_cast<int>(std::lround(theme::kCanvasWidth * dpi));
    height_px = static_cast<int>(std::lround(theme::kCanvasHeight * dpi));

    ball_center = config.ball_center ? POINT{config.ball_center->first, config.ball_center->second}
                                     : default_ball_center();
    ball_center = clamp_ball(ball_center);

    // 如果保存的位置在另一块不同 DPI 的显示器上，直接采用那块屏幕的缩放。
    const double target_dpi = platform::dpi_scale_at_point(ball_center);
    if (std::abs(target_dpi - dpi) > 0.01) {
      dpi = target_dpi;
      width_px = static_cast<int>(std::lround(theme::kCanvasWidth * dpi));
      height_px = static_cast<int>(std::lround(theme::kCanvasHeight * dpi));
      ball_center = clamp_ball(ball_center);
    }

    if (!canvas.resize(width_px, height_px)) {
      platform::log_error("WheelWindow: 画布创建失败");
      DestroyWindow(hwnd);
      return false;
    }
    config.ball_center = std::pair<int, int>{ball_center.x, ball_center.y};
    applied_scale_ = wheel_scale();
    phase = Phase::Collapsed;
    render();
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    render();
    return true;
  }

  void destroy() {
    if (hwnd != nullptr) {
      DestroyWindow(hwnd);
      hwnd = nullptr;
    }
  }

  void kill_timer() {
    if (timer_on && hwnd != nullptr) {
      KillTimer(hwnd, kTimerId);
    }
    timer_on = false;
  }

  // ---------------------------------------------------------------------
  // 坐标、命中测试
  // ---------------------------------------------------------------------
  [[nodiscard]] std::uint64_t now_ms() const { return GetTickCount64(); }

  [[nodiscard]] float L(float logical) const { return logical * static_cast<float>(dpi); }

  /// 当前设置中的悬浮球/轮盘大小比例（0.4–1.0；默认 0.5 = 原始尺寸的一半）。
  [[nodiscard]] float wheel_scale() const {
    return theme::clamp_wheel_scale(static_cast<float>(config.wheel_scale));
  }

  /// 设置里的“大小”变化后：重新把悬浮球夹到能让新尺寸完整展开的位置并持久化。
  void sync_scale_change() {
    const float current = wheel_scale();
    if (std::abs(current - applied_scale_) < 0.0001f) {
      return;
    }
    applied_scale_ = current;
    ball_center = clamp_ball(ball_center);
    config.ball_center = std::pair<int, int>{ball_center.x, ball_center.y};
    if (callbacks.on_position_changed) {
      callbacks.on_position_changed();
    }
  }

  [[nodiscard]] Gdiplus::PointF center() const {
    return Gdiplus::PointF(L(theme::kCenterX), L(theme::kCenterY));
  }

  [[nodiscard]] POINT origin() const {
    return POINT{static_cast<LONG>(std::lround(ball_center.x - theme::kCenterX * dpi)),
                 static_cast<LONG>(std::lround(ball_center.y - theme::kCenterY * dpi))};
  }

  [[nodiscard]] bool action_enabled(int index) const {
    return !callbacks.is_action_enabled || callbacks.is_action_enabled(index);
  }

  [[nodiscard]] POINT clamp_ball(POINT point) const {
    const HMONITOR monitor = MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (monitor != nullptr && GetMonitorInfoW(monitor, &info)) {
      const RECT& work = info.rcWork;
      const float s = wheel_scale();
      // 以“展开后的轮盘 + 阴影 + 调色盘/抽号卡片都留在工作区”为准，避免放大后被屏幕边缘裁掉。
      const int side_margin = static_cast<int>(std::lround(L(theme::wheel_radius(s) + 30.0f)));
      const int top_margin = static_cast<int>(
          std::lround(L(theme::kCenterY - theme::palette_y(s) + 8.0f)));
      int left = work.left + side_margin;
      int right = work.right - side_margin;
      if (left > right) {
        left = right = (work.left + work.right) / 2;
      }
      int top = work.top + top_margin;
      int bottom = work.bottom - side_margin;
      if (top > bottom) {
        top = bottom = (work.top + work.bottom) / 2;
      }
      point.x = std::clamp<LONG>(point.x, left, right);
      point.y = std::clamp<LONG>(point.y, top, bottom);
    }
    return point;
  }

  [[nodiscard]] POINT default_ball_center() const {
    const HMONITOR monitor = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    RECT work{0, 0, 1920, 1080};
    if (monitor != nullptr && GetMonitorInfoW(monitor, &info)) {
      work = info.rcWork;
    }
    const int height = work.bottom - work.top;
    // 默认靠右放置，但留出当前大小下完整轮盘 + 阴影的宽度。
    return POINT{work.right - static_cast<LONG>(std::lround(L(theme::wheel_radius(wheel_scale()) + 34.0f))),
                 work.top + static_cast<LONG>(std::lround(static_cast<double>(height) * 0.62))};
  }

  [[nodiscard]] Gdiplus::PointF action_center_px(int index, float radius_factor) const {
    const double rad = kActionAngleDeg[static_cast<std::size_t>(index)] * kPi / 180.0;
    const Gdiplus::PointF c = center();
    const float orbit = L(theme::orbit_radius(wheel_scale())) * radius_factor;
    return Gdiplus::PointF(c.X + static_cast<float>(std::cos(rad)) * orbit,
                           c.Y + static_cast<float>(std::sin(rad)) * orbit);
  }

  [[nodiscard]] Gdiplus::PointF swatch_center_px(int index) const {
    const float x = theme::kPaletteX + 50.0f + static_cast<float>(index % 3) * 76.0f;
    const float y = theme::palette_y(wheel_scale()) + 54.0f +
                    static_cast<float>(index / 3) * 34.0f;
    return Gdiplus::PointF(L(x), L(y));
  }

  [[nodiscard]] Gdiplus::PointF width_dot_center_px(int index) const {
    const float x = theme::kPaletteX + 50.0f + static_cast<float>(index) * 76.0f;
    const float y = theme::palette_y(wheel_scale()) + 133.0f;
    return Gdiplus::PointF(L(x), L(y));
  }

  [[nodiscard]] static float distance(float ax, float ay, float bx, float by) {
    const float dx = ax - bx;
    const float dy = ay - by;
    return std::sqrt(dx * dx + dy * dy);
  }

  [[nodiscard]] Hit hit_test(POINT client_px) const {
    const float x = static_cast<float>(client_px.x) / static_cast<float>(dpi);
    const float y = static_cast<float>(client_px.y) / static_cast<float>(dpi);
    const float s = wheel_scale();
    const float palette_top = theme::palette_y(s);

    if (phase == Phase::Collapsed) {
      if (distance(x, y, theme::kCenterX, theme::kCenterY) <=
          theme::ball_radius(s) + 1.5f) {
        return Hit{HitKind::Ball, -1};
      }
      return Hit{HitKind::Background, -1};
    }
    if (phase != Phase::Expanded) {
      return Hit{HitKind::Background, -1};
    }

    if (annotating && !roll.active) {
      const bool inside_panel = x >= theme::kPaletteX && x <= theme::kPaletteX + theme::kPaletteWidth &&
                                y >= palette_top && y <= palette_top + theme::kPaletteHeight;
      if (inside_panel) {
        for (int i = 0; i < static_cast<int>(core::AppConfig::kPaletteCount); ++i) {
          const float cx = theme::kPaletteX + 50.0f + static_cast<float>(i % 3) * 76.0f;
          const float cy = palette_top + 54.0f + static_cast<float>(i / 3) * 34.0f;
          if (distance(x, y, cx, cy) <= theme::kPaletteSwatchHitRadius) {
            return Hit{HitKind::Swatch, i};
          }
        }
        for (int i = 0; i < static_cast<int>(core::AppConfig::kPenWidthCount); ++i) {
          const float cx = theme::kPaletteX + 50.0f + static_cast<float>(i) * 76.0f;
          const float cy = palette_top + 133.0f;
          if (distance(x, y, cx, cy) <= theme::kPaletteDotHitRadius) {
            return Hit{HitKind::Width, i};
          }
        }
        return Hit{HitKind::Background, -1};  // 点中面板空白：吞掉，避免触发下层操作
      }
    }

    const float orbit = theme::orbit_radius(s);
    for (int i = 0; i < core::kActionCount; ++i) {
      const double rad = kActionAngleDeg[static_cast<std::size_t>(i)] * kPi / 180.0;
      const float cx = theme::kCenterX + static_cast<float>(std::cos(rad)) * orbit;
      const float cy = theme::kCenterY + static_cast<float>(std::sin(rad)) * orbit;
      if (distance(x, y, cx, cy) <= theme::action_radius(s) + 2.5f) {
        return Hit{HitKind::Action, i};
      }
    }
    if (distance(x, y, theme::kCenterX, theme::kCenterY) <= theme::center_radius(s) + 3.5f) {
      return Hit{HitKind::Center, -1};
    }
    return Hit{HitKind::Background, -1};
  }

  [[nodiscard]] bool hover_is_hand() const {
    if (phase == Phase::Collapsed) {
      return hover.kind == HitKind::Ball;
    }
    if (phase != Phase::Expanded) {
      return false;
    }
    switch (hover.kind) {
      case HitKind::Center:
      case HitKind::Swatch:
      case HitKind::Width:
        return true;
      case HitKind::Action:
        return action_enabled(hover.index);
      default:
        return false;
    }
  }

  // ---------------------------------------------------------------------
  // 状态切换 / 动画计时
  // ---------------------------------------------------------------------
  void sync_timer() {
    if (hwnd == nullptr) {
      timer_on = false;
      return;
    }
    const std::uint64_t now = now_ms();
    const bool need_phase = phase == Phase::Expanding || phase == Phase::Collapsing;
    const bool need_roll = roll.active && (!roll.settled ||
                                           now < roll.settled_ms + static_cast<std::uint64_t>(kHighlightMs + 80));
    const bool need = need_phase || need_roll;
    if (need && !timer_on) {
      SetTimer(hwnd, kTimerId, kFrameIntervalMs, nullptr);
      timer_on = true;
    } else if (!need && timer_on) {
      KillTimer(hwnd, kTimerId);
      timer_on = false;
    }
  }

  void begin_expand() {
    if (phase != Phase::Collapsed) {
      return;
    }
    phase = Phase::Expanding;
    anim_start_ms = now_ms();
    hover = Hit{};
    pressed = Hit{};
    render();
    sync_timer();
  }

  void begin_collapse() {
    if (phase != Phase::Expanded || roll.active) {
      return;
    }
    phase = Phase::Collapsing;
    anim_start_ms = now_ms();
    hover = Hit{};
    pressed = Hit{};
    if (callbacks.on_collapse_started) {
      callbacks.on_collapse_started();
    }
    render();
    sync_timer();
  }

  void activate(const Hit& hit) {
    switch (hit.kind) {
      case HitKind::Center:
        begin_collapse();
        break;
      case HitKind::Action:
        if (action_enabled(hit.index) && callbacks.on_action) {
          callbacks.on_action(hit.index);
        }
        break;
      case HitKind::Swatch:
        if (hit.index >= 0 && hit.index < static_cast<int>(core::AppConfig::kPaletteCount)) {
          config.active_color = hit.index;
          if (callbacks.on_pen_changed) callbacks.on_pen_changed();
        }
        break;
      case HitKind::Width:
        if (hit.index >= 0 && hit.index < static_cast<int>(core::AppConfig::kPenWidthCount)) {
          config.active_width = hit.index;
          if (callbacks.on_pen_changed) callbacks.on_pen_changed();
        }
        break;
      default:
        break;
    }
  }

  // ---------------------------------------------------------------------
  // 抽取动画数据
  // ---------------------------------------------------------------------
  [[nodiscard]] core::Student pick_candidate(const core::Student& previous) {
    const auto& remaining = session.remaining();
    if (remaining.empty()) {
      return previous;
    }
    std::uniform_int_distribution<std::size_t> distribution(0, remaining.size() - 1);
    std::size_t index = distribution(rng);
    if (remaining.size() > 1 && remaining[index].id == previous.id) {
      index = (index + 1) % remaining.size();
    }
    return remaining[index];
  }

  [[nodiscard]] bool begin_roll() {
    if (phase != Phase::Expanded || roll.active) {
      return false;
    }
    if (session.empty()) {
      session.reset();  // “抽完时重置”的兜底；Application 也会在收起时重置。
    }
    if (session.empty()) {
      return false;
    }
    roll = RollState{};
    roll.active = true;
    roll.started_ms = now_ms();

    // 跳字节奏：间隔从约 46ms 开始按 1.115 倍递增，直到接近总时长 → 明显减速。
    double time = 0.0;
    double interval = 46.0;
    while (time + interval < static_cast<double>(kRollTotalMs - 160)) {
      time += interval;
      roll.switch_times_ms.push_back(static_cast<int>(time));
      interval *= 1.115;
    }
    roll.candidate = pick_candidate(core::Student{});
    if (callbacks.on_modal_begin) callbacks.on_modal_begin();
    render();
    sync_timer();
    platform::log_info("roll-call animation started");
    return true;
  }

  void advance_roll(std::uint64_t now) {
    if (!roll.active || roll.settled) {
      return;
    }
    const std::uint64_t elapsed = now - roll.started_ms;
    while (roll.next_switch < roll.switch_times_ms.size() &&
           elapsed >= static_cast<std::uint64_t>(roll.switch_times_ms[roll.next_switch])) {
      roll.candidate = pick_candidate(roll.candidate);
      ++roll.next_switch;
    }
    if (elapsed >= static_cast<std::uint64_t>(kRollTotalMs)) {
      std::optional<core::Student> chosen = session.draw(rng);
      if (!chosen) {
        // 理论上只有外部把名单清空才会到这里：安全取消，不展示任何结果。
        roll = RollState{};
        if (callbacks.on_modal_end) callbacks.on_modal_end();
        return;
      }
      roll.result = *chosen;
      roll.candidate = *chosen;
      roll.settled = true;
      roll.settled_ms = now;
      if (session.empty()) {
        session.reset();  // “抽完时重置”
      }
      platform::log_info("roll-call finished: id=" + roll.result.id);
    }
  }

  void dismiss_roll() {
    if (!roll.active) {
      return;
    }
    const bool settled = roll.settled;
    roll = RollState{};
    if (callbacks.on_modal_end) callbacks.on_modal_end();
    render();
    sync_timer();
    platform::log_info(settled ? "roll-call result dismissed" : "roll-call cancelled by click");
  }

  void tick() {
    const std::uint64_t now = now_ms();
    bool collapse_finished = false;
    const core::UnfoldTiming timing;
    if (phase == Phase::Expanding) {
      if (now - anim_start_ms >=
          static_cast<std::uint64_t>(core::total_duration_ms(true, timing))) {
        phase = Phase::Expanded;
      }
    } else if (phase == Phase::Collapsing) {
      if (now - anim_start_ms >=
          static_cast<std::uint64_t>(core::total_duration_ms(false, timing))) {
        phase = Phase::Collapsed;
        collapse_finished = true;
      }
    }
    if (roll.active) {
      advance_roll(now);
    }
    render();
    sync_timer();
    if (collapse_finished && callbacks.on_collapse_finished) {
      // 回调里 Application 会重置 DrawSession（临时列表）。
      callbacks.on_collapse_finished();
    }
  }

  // ---------------------------------------------------------------------
  // 绘制
  // ---------------------------------------------------------------------
  void draw_disc(Gdiplus::Graphics& g, const Gdiplus::PointF& c, float scale, float alpha);
  void draw_ball(Gdiplus::Graphics& g, const Gdiplus::PointF& c, float scale, float alpha,
                 bool hovered, bool is_pressed);
  void draw_action(Gdiplus::Graphics& g, int index, const Gdiplus::PointF& pos, float scale,
                   float alpha, bool hovered, bool is_pressed, bool enabled, bool active_toggle);
  void draw_center(Gdiplus::Graphics& g, const Gdiplus::PointF& c, float scale, float alpha,
                   bool hovered, bool is_pressed);
  void draw_palette(Gdiplus::Graphics& g);
  void draw_popup(Gdiplus::Graphics& g, std::uint64_t now);

  void render() {
    if (hwnd == nullptr || width_px <= 0 || canvas.width() != width_px) {
      return;
    }
    Gdiplus::Graphics& g = canvas.begin_frame();
    const float d = static_cast<float>(dpi);
    const std::uint64_t now = now_ms();
    const core::UnfoldTiming timing;
    const double anim_elapsed =
        (phase == Phase::Expanding || phase == Phase::Collapsing)
            ? static_cast<double>(now - anim_start_ms)
            : 0.0;
    const Gdiplus::PointF c = center();

    float disc_scale = 0.0f;
    float disc_alpha = 0.0f;
    if (phase == Phase::Expanded) {
      disc_scale = 1.0f;
      disc_alpha = 1.0f;
    } else if (phase == Phase::Expanding) {
      const double p = core::clamp01(anim_elapsed / static_cast<double>(timing.disc_ms));
      disc_scale = static_cast<float>(core::ease_out_back(p, 1.05));
      disc_alpha = static_cast<float>(core::clamp01(p * 1.35));
    } else if (phase == Phase::Collapsing) {
      const double p = core::clamp01(anim_elapsed / static_cast<double>(timing.close_disc_ms));
      disc_scale = static_cast<float>(1.0 - core::ease_in_out_cubic(p));
      disc_alpha = static_cast<float>(1.0 - core::clamp01((p - 0.6) / 0.4));
    }

    if (disc_scale > 0.02f) {
      draw_disc(g, c, disc_scale, disc_alpha);

      for (int i = 0; i < core::kActionCount; ++i) {
        float radial = 1.0f;
        float scale = 1.0f;
        float alpha = 1.0f;
        if (phase == Phase::Expanding) {
          const double p = core::clamp01(
              (anim_elapsed - static_cast<double>(core::open_delay_ms(i, timing))) /
              static_cast<double>(timing.item_ms));
          radial = static_cast<float>(core::ease_out_back(p, 1.5));
          scale = static_cast<float>(0.3 + 0.7 * core::ease_out_cubic(p));
          alpha = static_cast<float>(core::clamp01(p * 1.8));
        } else if (phase == Phase::Collapsing) {
          const double p = core::clamp01(
              (anim_elapsed - static_cast<double>(core::close_delay_ms(i, timing))) /
              static_cast<double>(timing.close_ms));
          radial = static_cast<float>(1.0 - core::ease_in_back(p, 1.45));
          scale = static_cast<float>(1.0 - 0.68 * core::ease_in_cubic(p));
          alpha = static_cast<float>(core::clamp01(1.0 - core::ease_in_cubic(p)));
        }
        if (alpha <= 0.01f || radial <= 0.0f) {
          continue;
        }
        const Gdiplus::PointF pos = action_center_px(i, radial);
        const Hit expected_action{HitKind::Action, i};
        const bool hovered = phase == Phase::Expanded && hover == expected_action;
        const bool pressed_here = phase == Phase::Expanded && pressed == expected_action;
        const bool enabled = action_enabled(i);
        const bool active_toggle = i == 1 && annotating;
        draw_action(g, i, pos, scale, alpha, hovered, pressed_here, enabled, active_toggle);
      }

      {
        float cscale = 1.0f;
        float calpha = 1.0f;
        if (phase == Phase::Expanding) {
          const double p = core::clamp01(anim_elapsed / static_cast<double>(timing.disc_ms));
          cscale = static_cast<float>(0.7 + 0.3 * core::ease_out_back(p, 1.2));
          calpha = static_cast<float>(core::clamp01(p * 1.5));
        } else if (phase == Phase::Collapsing) {
          const double p = core::clamp01(anim_elapsed / static_cast<double>(timing.close_disc_ms));
          cscale = static_cast<float>(1.0 - 0.3 * core::ease_in_cubic(p));
          calpha = static_cast<float>(1.0 - core::clamp01((p - 0.3) / 0.5));
        }
        if (calpha > 0.01f) {
          draw_center(g, c, cscale, calpha,
                      phase == Phase::Expanded && hover.kind == HitKind::Center,
                      phase == Phase::Expanded && pressed.kind == HitKind::Center);
        }
      }
    }

    // 悬浮球：收起时显示；展开时淡出；收起动画末段再淡入。
    float ball_alpha = 0.0f;
    float ball_scale = 1.0f;
    if (phase == Phase::Collapsed) {
      ball_alpha = 1.0f;
    } else if (phase == Phase::Expanding) {
      const double p = core::clamp01(anim_elapsed / (timing.disc_ms * 0.55));
      ball_alpha = static_cast<float>(1.0 - core::ease_in_cubic(p));
      ball_scale = static_cast<float>(1.0 - 0.25 * core::ease_in_cubic(p));
    } else if (phase == Phase::Collapsing) {
      const double p = core::clamp01(
          (anim_elapsed - timing.close_disc_ms * 0.35) / (timing.close_disc_ms * 0.65));
      ball_alpha = static_cast<float>(core::ease_out_cubic(p));
      ball_scale = static_cast<float>(0.72 + 0.28 * core::ease_out_back(p, 1.3));
    }
    if (ball_alpha > 0.01f) {
      draw_ball(g, c, ball_scale, ball_alpha,
                phase == Phase::Collapsed && hover.kind == HitKind::Ball,
                phase == Phase::Collapsed && ball_pressed && !dragging_ball);
    }

    if (annotating && phase == Phase::Expanded && !roll.active) {
      draw_palette(g);
    }
    if (roll.active) {
      draw_popup(g, now);
    }

    const POINT window_origin = origin();
    (void)canvas.present(hwnd, window_origin.x, window_origin.y);
    (void)d;
  }

  // ---------------------------------------------------------------------
  // 窗口消息
  // ---------------------------------------------------------------------
  LRESULT handle_message(UINT message, WPARAM wparam, LPARAM lparam) {
    if (callbacks.on_message && callbacks.on_message(message, wparam, lparam)) {
      return 0;
    }
    switch (message) {
      case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
      case WM_SETCURSOR:
        if (LOWORD(lparam) == HTCLIENT) {
          SetCursor(LoadCursorW(nullptr, hover_is_hand() ? IDC_HAND : IDC_ARROW));
          return TRUE;
        }
        break;
      case WM_MOUSEMOVE:
        on_mouse_move(wparam, lparam);
        return 0;
      case WM_LBUTTONDOWN:
        on_lbutton_down(wparam, lparam);
        return 0;
      case WM_LBUTTONUP:
        on_lbutton_up(wparam, lparam);
        return 0;
      case WM_MOUSELEAVE:
        tracking_mouse = false;
        if (!dragging_ball) {
          const Hit none{};
          if (!(hover == none)) {
            hover = none;
            render();
          }
        }
        return 0;
      case WM_CAPTURECHANGED:
        on_capture_changed();
        return 0;
      case WM_TIMER:
        if (wparam == kTimerId) {
          tick();
        }
        return 0;
      case WM_DPICHANGED:
        on_dpi_changed(HIWORD(wparam));
        return 0;
      case WM_DISPLAYCHANGE:
        ball_center = clamp_ball(ball_center);
        render();
        return 0;
      case WM_ERASEBKGND:
        return 1;
      case WM_PAINT: {
        PAINTSTRUCT paint{};
        BeginPaint(hwnd, &paint);
        EndPaint(hwnd, &paint);
        return 0;
      }
      case WM_DESTROY:
        kill_timer();
        hwnd = nullptr;
        PostQuitMessage(0);
        return 0;
      default:
        if (message == show_settings_message && message != 0) {
          if (callbacks.on_show_settings_request) callbacks.on_show_settings_request();
          return 0;
        }
        if (message == taskbar_created_message && message != 0) {
          if (callbacks.on_taskbar_restarted) callbacks.on_taskbar_restarted();
          return 0;
        }
        break;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
  }

  [[nodiscard]] POINT client_to_screen(POINT client) const {
    ClientToScreen(hwnd, &client);
    return client;
  }

  void on_mouse_move(WPARAM /*wparam*/, LPARAM lparam) {
    const POINT cursor{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
    if (ball_pressed) {
      const POINT screen = client_to_screen(cursor);
      if (!dragging_ball) {
        const LONG dx = screen.x - drag_start_cursor.x;
        const LONG dy = screen.y - drag_start_cursor.y;
        const int threshold =
            std::max(GetSystemMetrics(SM_CXDRAG) / 2 + 1,
                     static_cast<int>(std::lround(L(5.0f))));
        if (static_cast<long long>(dx) * dx + static_cast<long long>(dy) * dy >
            static_cast<long long>(threshold) * threshold) {
          dragging_ball = true;
        }
      }
      if (dragging_ball) {
        ball_center = clamp_ball(POINT{drag_start_ball.x + (screen.x - drag_start_cursor.x),
                                       drag_start_ball.y + (screen.y - drag_start_cursor.y)});
        render();
        return;
      }
    }

    const Hit current = hit_test(cursor);
    if (!(current == hover)) {
      hover = current;
      render();
    }
    if (!tracking_mouse) {
      TRACKMOUSEEVENT track{};
      track.cbSize = sizeof(track);
      track.dwFlags = TME_LEAVE;
      track.hwndTrack = hwnd;
      TrackMouseEvent(&track);
      tracking_mouse = true;
    }
  }

  void on_lbutton_down(WPARAM /*wparam*/, LPARAM lparam) {
    const POINT cursor{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
    const Hit hit = hit_test(cursor);
    if (phase == Phase::Collapsed) {
      if (hit.kind == HitKind::Ball) {
        ball_pressed = true;
        dragging_ball = false;
        drag_start_cursor = client_to_screen(cursor);
        drag_start_ball = ball_center;
        SetCapture(hwnd);
        hover = hit;
        render();
      }
      return;
    }
    if (phase != Phase::Expanded) {
      return;
    }
    const bool actionable = hit.kind == HitKind::Center || hit.kind == HitKind::Swatch ||
                            hit.kind == HitKind::Width ||
                            (hit.kind == HitKind::Action && action_enabled(hit.index));
    if (actionable) {
      pressed = hit;
      SetCapture(hwnd);
      render();
    }
  }

  void on_lbutton_up(WPARAM /*wparam*/, LPARAM lparam) {
    const POINT cursor{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
    if (ball_pressed || dragging_ball) {
      const bool was_drag = dragging_ball;
      ball_pressed = false;
      dragging_ball = false;
      if (GetCapture() == hwnd) {
        ReleaseCapture();
      }
      if (!was_drag) {
        if (hit_test(cursor).kind == HitKind::Ball) {
          begin_expand();
        }
      } else {
        ball_center = clamp_ball(ball_center);
        config.ball_center = std::pair<int, int>{ball_center.x, ball_center.y};
        if (callbacks.on_position_changed) callbacks.on_position_changed();
        render();
      }
      return;
    }
    if (pressed.kind != HitKind::None) {
      const Hit previous_press = pressed;
      pressed = Hit{};
      if (GetCapture() == hwnd) {
        ReleaseCapture();
      }
      const Hit released = hit_test(cursor);
      if (released == previous_press) {
        activate(released);
      }
      render();
    }
  }

  void on_capture_changed() {
    if (GetCapture() == hwnd) {
      return;
    }
    if (ball_pressed || dragging_ball) {
      const bool was_drag = dragging_ball;
      ball_pressed = false;
      dragging_ball = false;
      if (was_drag) {
        ball_center = clamp_ball(ball_center);
        config.ball_center = std::pair<int, int>{ball_center.x, ball_center.y};
        if (callbacks.on_position_changed) callbacks.on_position_changed();
      }
    }
    pressed = Hit{};
    render();
  }

  void on_dpi_changed(WORD dpi_value) {
    const double new_dpi = dpi_value > 0 ? static_cast<double>(dpi_value) / 96.0 : dpi;
    if (std::abs(new_dpi - dpi) < 0.001) {
      return;
    }
    dpi = new_dpi;
    width_px = static_cast<int>(std::lround(theme::kCanvasWidth * dpi));
    height_px = static_cast<int>(std::lround(theme::kCanvasHeight * dpi));
    ball_center = clamp_ball(ball_center);
    if (!canvas.resize(width_px, height_px)) {
      return;
    }
    const POINT o = origin();
    SetWindowPos(hwnd, nullptr, o.x, o.y, width_px, height_px, SWP_NOZORDER | SWP_NOACTIVATE);
    render();
  }

  // ---------------------------------------------------------------------
  // 状态
  // ---------------------------------------------------------------------
  WheelWindow* owner = nullptr;
  HINSTANCE instance = nullptr;
  HWND hwnd = nullptr;
  core::AppConfig& config;
  core::DrawSession& session;
  std::mt19937& rng;
  Callbacks callbacks;

  LayeredCanvas canvas;
  std::vector<SvgIcon> action_icons;
  SvgIcon ball_icon;
  SvgIcon back_icon;

  Phase phase = Phase::Collapsed;
  std::uint64_t anim_start_ms = 0;
  double dpi = 1.0;
  int width_px = 0;
  int height_px = 0;
  POINT ball_center{};
  float applied_scale_ = -1.0f;
  bool annotating = false;

  Hit hover{};
  Hit pressed{};
  bool ball_pressed = false;
  bool dragging_ball = false;
  POINT drag_start_cursor{};
  POINT drag_start_ball{};
  bool tracking_mouse = false;
  bool timer_on = false;
  RollState roll;

  UINT show_settings_message = 0;
  UINT taskbar_created_message = 0;
};

// ---------------------------------------------------------------------------
// 各部分的绘制实现
// ---------------------------------------------------------------------------

void WheelWindow::Impl::draw_disc(Gdiplus::Graphics& g, const Gdiplus::PointF& c, float scale,
                                  float alpha) {
  const float ws = wheel_scale();
  const float radius = L(theme::wheel_radius(ws)) * scale;
  if (radius < 1.0f) {
    return;
  }
  const float spread = L(26.0f * ws);
  Gdiplus::GraphicsPath shadow;
  shadow.AddEllipse(c.X - radius - spread, c.Y - radius - spread + L(8.0f * ws),
                    (radius + spread) * 2.0f, (radius + spread) * 2.0f);
  fill_soft_shadow(g, shadow, Gdiplus::PointF(c.X, c.Y + L(10.0f * ws)),
                   static_cast<int>(84.0f * alpha));

  Gdiplus::GraphicsPath disc;
  disc.AddEllipse(c.X - radius, c.Y - radius, radius * 2.0f, radius * 2.0f);

  // 灰白半透明玻璃：上浅下深的低饱和灰白渐变，alpha 约 0.73–0.81，明显比旧蓝色主题更通透。
  Gdiplus::LinearGradientBrush gradient(
      Gdiplus::PointF(c.X - radius * 0.6f, c.Y - radius),
      Gdiplus::PointF(c.X + radius * 0.5f, c.Y + radius),
      argb(static_cast<int>(206.0f * alpha), 0xF8FAFC),
      argb(static_cast<int>(186.0f * alpha), 0xC8D0DA));
  g.FillPath(&gradient, &disc);

  {
    Gdiplus::LinearGradientBrush gloss(
        Gdiplus::PointF(c.X, c.Y - radius), Gdiplus::PointF(c.X, c.Y + radius),
        argb(static_cast<int>(72.0f * alpha), 0xFFFFFF), argb(0, 0xFFFFFF));
    g.FillPath(&gloss, &disc);
  }

  Gdiplus::Pen inner(argb(static_cast<int>(70.0f * alpha), 0xFFFFFF), L(1.0f));
  g.DrawEllipse(&inner, c.X - radius * 0.87f, c.Y - radius * 0.87f, radius * 1.74f, radius * 1.74f);
  // 外缘：深灰细描边保证在浅色壁纸上也有边界，内侧再叠一条白色高光线形成磨砂玻璃厚度。
  Gdiplus::Pen outer_edge(argb(static_cast<int>(72.0f * alpha), 0x64748B), L(1.3f));
  g.DrawEllipse(&outer_edge, c.X - radius, c.Y - radius, radius * 2.0f, radius * 2.0f);
  Gdiplus::Pen rim(argb(static_cast<int>(205.0f * alpha), 0xFFFFFF), L(1.4f));
  g.DrawEllipse(&rim, c.X - radius + L(1.4f), c.Y - radius + L(1.4f), radius * 2.0f - L(2.8f),
                radius * 2.0f - L(2.8f));
}

void WheelWindow::Impl::draw_ball(Gdiplus::Graphics& g, const Gdiplus::PointF& c, float scale,
                                  float alpha, bool hovered, bool is_pressed) {
  const float ws = wheel_scale();
  float radius = L(theme::ball_radius(ws)) * scale;
  if (hovered) radius *= 1.04f;
  if (is_pressed) radius *= 0.96f;

  const float spread = L(22.0f * ws);
  Gdiplus::GraphicsPath shadow;
  shadow.AddEllipse(c.X - radius - spread, c.Y - radius - spread + L(6.0f * ws),
                    (radius + spread) * 2.0f, (radius + spread) * 2.0f);
  fill_soft_shadow(g, shadow, Gdiplus::PointF(c.X, c.Y + L(8.0f * ws)),
                   static_cast<int>((hovered ? 78.0f : 62.0f) * alpha));

  Gdiplus::GraphicsPath body;
  body.AddEllipse(c.X - radius, c.Y - radius, radius * 2.0f, radius * 2.0f);
  // 半透明灰白玻璃球：alpha 约 0.70–0.80，白色高光 + 深灰图形保证在明暗壁纸上都能看清。
  const float top_alpha = hovered ? 210.0f : 200.0f;
  const float bottom_alpha = hovered ? 188.0f : 178.0f;
  Gdiplus::LinearGradientBrush fill(
      Gdiplus::PointF(c.X - radius * 0.45f, c.Y - radius),
      Gdiplus::PointF(c.X + radius * 0.5f, c.Y + radius),
      argb(static_cast<int>(top_alpha * alpha), 0xFFFFFF),
      argb(static_cast<int>(bottom_alpha * alpha), 0xC5CDD8));
  g.FillPath(&fill, &body);

  {
    Gdiplus::LinearGradientBrush gloss(
        Gdiplus::PointF(c.X, c.Y - radius), Gdiplus::PointF(c.X, c.Y + radius),
        argb(static_cast<int>(90.0f * alpha), 0xFFFFFF), argb(0, 0xFFFFFF));
    g.FillPath(&gloss, &body);
    Gdiplus::SolidBrush specular(argb(static_cast<int>(86.0f * alpha), 0xFFFFFF));
    g.FillEllipse(&specular, c.X - radius * 0.56f, c.Y - radius * 0.78f, radius * 0.78f,
                  radius * 0.32f);
  }

  Gdiplus::Pen outline(argb(static_cast<int>(88.0f * alpha), 0x64748B), L(1.2f));
  g.DrawEllipse(&outline, c.X - radius, c.Y - radius, radius * 2.0f, radius * 2.0f);
  Gdiplus::Pen rim(argb(static_cast<int>(205.0f * alpha), 0xFFFFFF), L(1.2f));
  g.DrawEllipse(&rim, c.X - radius + L(1.2f), c.Y - radius + L(1.2f), radius * 2.0f - L(2.4f),
                radius * 2.0f - L(2.4f));

  IconPaint paint;
  paint.alpha_scale = 2.0f * alpha;
  paint.fill_override = 0x334155;
  paint.stroke_override = 0x334155;
  ball_icon.draw(g, c.X, c.Y, L(47.0f * ws) * scale, paint);
}

void WheelWindow::Impl::draw_action(Gdiplus::Graphics& g, int index, const Gdiplus::PointF& pos,
                                    float scale, float alpha, bool hovered, bool is_pressed,
                                    bool enabled, bool active_toggle) {
  const float ws = wheel_scale();
  float radius = L(theme::action_radius(ws)) * scale;
  if (hovered) radius *= 1.06f;
  if (is_pressed) radius *= 0.96f;

  if (hovered) {
    Gdiplus::GraphicsPath halo;
    const float glow = radius + L(8.0f * ws);
    halo.AddEllipse(pos.X - glow, pos.Y - glow, glow * 2.0f, glow * 2.0f);
    Gdiplus::SolidBrush brush(argb(static_cast<int>(20.0f * alpha), 0x475569));
    g.FillPath(&brush, &halo);
  }

  const int fill_alpha = enabled ? (hovered ? 215 : (active_toggle ? 200 : 145)) : 95;
  Gdiplus::SolidBrush fill(argb(static_cast<int>(fill_alpha * alpha), 0xFFFFFF));
  g.FillEllipse(&fill, pos.X - radius, pos.Y - radius, radius * 2.0f, radius * 2.0f);

  if (hovered || active_toggle) {
    Gdiplus::Pen outer(argb(static_cast<int>((active_toggle ? 175 : 100) * alpha), 0x475569),
                       L(1.4f));
    const float r = radius + L(4.0f * ws);
    g.DrawEllipse(&outer, pos.X - r, pos.Y - r, r * 2.0f, r * 2.0f);
  }
  Gdiplus::Pen rim(argb(static_cast<int>((hovered ? 165 : 95) * alpha), 0x64748B), L(1.15f));
  g.DrawEllipse(&rim, pos.X - radius + L(0.6f), pos.Y - radius + L(0.6f),
                radius * 2.0f - L(1.2f), radius * 2.0f - L(1.2f));

  IconPaint paint;
  paint.alpha_scale = (enabled ? (hovered ? 2.15f : 1.95f) : 0.85f) * alpha;
  paint.fill_override = 0x2F3B4D;
  paint.stroke_override = 0x2F3B4D;
  // 设置齿轮的文字位于未填充的圆孔（浅色按钮底）上，用深色；其余三枚带字图标是
  // 深色形状上的浅色字，否则会失去对比。
  paint.text_override = (index == 4) ? 0x2F3B4D : 0xF8FAFC;
  action_icons[static_cast<std::size_t>(index)].draw(
      g, pos.X, pos.Y - L(1.0f) * scale,
      L(kIconHeights[static_cast<std::size_t>(index)] * ws) * scale, paint);

  // 标签保持可读：字号下限 9–10.5，不随小尺寸线性缩到难以辨认；较大尺寸下随比例增长。
  const float label_px = L(theme::label_font_px(ws)) * std::max(0.6f, scale);
  const float label_cy = pos.Y + L(theme::label_offset(ws)) * scale;
  const std::wstring_view label = kActionLabels[static_cast<std::size_t>(index)];
  const Gdiplus::Color shadow(
      static_cast<BYTE>(std::clamp(static_cast<int>(175.0f * alpha), 0, 255)), 255, 255, 255);
  draw_text_centered(g, label, pos.X, label_cy + L(1.0f), label_px, Gdiplus::FontStyleRegular,
                     shadow);
  const int text_alpha =
      std::clamp(static_cast<int>((enabled ? 250.0f : 135.0f) * alpha), 0, 255);
  const Gdiplus::Color text(static_cast<BYTE>(text_alpha),
                            enabled ? static_cast<BYTE>(31) : static_cast<BYTE>(100),
                            enabled ? static_cast<BYTE>(41) : static_cast<BYTE>(116),
                            enabled ? static_cast<BYTE>(55) : static_cast<BYTE>(139));
  draw_text_centered(g, label, pos.X, label_cy, label_px, Gdiplus::FontStyleRegular, text);
}

void WheelWindow::Impl::draw_center(Gdiplus::Graphics& g, const Gdiplus::PointF& c, float scale,
                                    float alpha, bool hovered, bool is_pressed) {
  const float ws = wheel_scale();
  float radius = L(theme::center_radius(ws)) * scale;
  if (hovered) radius *= 1.06f;
  if (is_pressed) radius *= 0.95f;
  Gdiplus::SolidBrush fill(argb(static_cast<int>((hovered ? 228 : 175) * alpha), 0xFFFFFF));
  g.FillEllipse(&fill, c.X - radius, c.Y - radius, radius * 2.0f, radius * 2.0f);
  Gdiplus::Pen rim(argb(static_cast<int>((hovered ? 180 : 115) * alpha), 0x64748B), L(1.3f));
  g.DrawEllipse(&rim, c.X - radius, c.Y - radius, radius * 2.0f, radius * 2.0f);

  IconPaint paint;
  paint.alpha_scale = 2.05f * alpha;
  paint.fill_override = 0xFFFFFF;
  paint.stroke_override = 0x334155;
  back_icon.draw(g, c.X, c.Y, L(38.0f * ws) * scale, paint);
}

void WheelWindow::Impl::draw_palette(Gdiplus::Graphics& g) {
  const float x = L(theme::kPaletteX);
  const float y = L(theme::palette_y(wheel_scale()));
  const float w = L(theme::kPaletteWidth);
  const float h = L(theme::kPaletteHeight);
  const Gdiplus::RectF card(x, y, w, h);

  Gdiplus::GraphicsPath shadow;
  build_rounded_rect_path(shadow,
                          Gdiplus::RectF(x - L(16.0f), y - L(14.0f), w + L(32.0f), h + L(32.0f)),
                          L(32.0f));
  fill_soft_shadow(g, shadow, Gdiplus::PointF(x + w * 0.5f, y + h * 0.5f + L(4.0f)), 92);

  Gdiplus::GraphicsPath body;
  build_rounded_rect_path(body, card, L(22.0f));
  Gdiplus::SolidBrush fill(argb(249, 0xFFFFFF));
  g.FillPath(&fill, &body);
  Gdiplus::Pen border(argb(180, 0xE2E8F0), L(1.0f));
  g.DrawPath(&border, &body);

  draw_text(g, L"批注调色盘", Gdiplus::RectF(x + L(18.0f), y + L(11.0f), w * 0.5f, L(22.0f)),
            L(11.6f), Gdiplus::FontStyleBold, argb(255, 0x475569), Gdiplus::StringAlignmentNear,
            Gdiplus::StringAlignmentCenter);
  draw_text(g, L"选色 · 粗细", Gdiplus::RectF(x + w - L(136.0f), y + L(11.0f), L(118.0f), L(22.0f)),
            L(10.2f), Gdiplus::FontStyleRegular, argb(255, 0x94A3B8), Gdiplus::StringAlignmentFar,
            Gdiplus::StringAlignmentCenter);

  const float swatch_radius = L(theme::kPaletteSwatchRadius);
  for (int i = 0; i < static_cast<int>(core::AppConfig::kPaletteCount); ++i) {
    const Gdiplus::PointF p = swatch_center_px(i);
    const bool selected = config.active_color == i;
    const bool hov = hover == Hit{HitKind::Swatch, i};
    if (selected || hov) {
      const float ring_radius = swatch_radius + L(selected ? 5.6f : 4.2f);
      Gdiplus::Pen ring(argb(selected ? 255 : 130, selected ? 0x334155 : 0x94A3B8),
                        L(selected ? 2.2f : 1.6f));
      g.DrawEllipse(&ring, p.X - ring_radius, p.Y - ring_radius, ring_radius * 2.0f,
                    ring_radius * 2.0f);
    }
    Gdiplus::SolidBrush brush(argb(255, config.palette[static_cast<std::size_t>(i)]));
    g.FillEllipse(&brush, p.X - swatch_radius, p.Y - swatch_radius, swatch_radius * 2.0f,
                  swatch_radius * 2.0f);
    const Gdiplus::Color border_color =
        config.palette[static_cast<std::size_t>(i)] == 0xFFFFFF ? argb(140, 0xCBD5E1)
                                                                 : argb(48, 0x0F172A);
    Gdiplus::Pen swatch_border(border_color, L(1.0f));
    g.DrawEllipse(&swatch_border, p.X - swatch_radius + L(0.5f), p.Y - swatch_radius + L(0.5f),
                  swatch_radius * 2.0f - L(1.0f), swatch_radius * 2.0f - L(1.0f));
  }

  Gdiplus::Pen separator(argb(255, 0xE2E8F0), L(1.0f));
  g.DrawLine(&separator, x + L(18.0f), y + L(113.0f), x + w - L(18.0f), y + L(113.0f));

  for (int i = 0; i < static_cast<int>(core::AppConfig::kPenWidthCount); ++i) {
    const Gdiplus::PointF p = width_dot_center_px(i);
    const bool selected = config.active_width == i;
    const bool hov = hover == Hit{HitKind::Width, i};
    if (selected || hov) {
      const float ring_radius = L(17.0f);
      Gdiplus::Pen ring(argb(selected ? 255 : 130, selected ? 0x334155 : 0x94A3B8),
                        L(selected ? 2.2f : 1.6f));
      g.DrawEllipse(&ring, p.X - ring_radius, p.Y - ring_radius, ring_radius * 2.0f,
                    ring_radius * 2.0f);
    }
    const float dot_radius = L(2.6f + static_cast<float>(i) * 2.2f);
    Gdiplus::SolidBrush dot(argb(255, 0x1E293B));
    g.FillEllipse(&dot, p.X - dot_radius, p.Y - dot_radius, dot_radius * 2.0f, dot_radius * 2.0f);
  }
}

void WheelWindow::Impl::draw_popup(Gdiplus::Graphics& g, std::uint64_t now) {
  const float x = L(theme::kPopupX);
  const float y = L(theme::popup_y(wheel_scale()));
  const float w = L(theme::kPopupWidth);
  const float h = L(theme::kPopupHeight);
  const std::uint64_t elapsed = now - roll.started_ms;
  const double highlight = roll.settled
                               ? core::clamp01(static_cast<double>(now - roll.settled_ms) /
                                               static_cast<double>(kHighlightMs))
                               : 0.0;

  Gdiplus::GraphicsPath shadow;
  build_rounded_rect_path(shadow,
                          Gdiplus::RectF(x - L(18.0f), y - L(14.0f), w + L(36.0f), h + L(36.0f)),
                          L(36.0f));
  fill_soft_shadow(g, shadow, Gdiplus::PointF(x + w * 0.5f, y + h * 0.5f + L(5.0f)), 110);

  Gdiplus::GraphicsPath card;
  build_rounded_rect_path(card, Gdiplus::RectF(x, y, w, h), L(24.0f));
  Gdiplus::SolidBrush white(argb(248, 0xFFFFFF));
  g.FillPath(&white, &card);

  if (roll.settled && highlight < 1.0) {
    const float strength = static_cast<float>(std::sin(kPi * highlight));
    if (strength > 0.001f) {
      const Gdiplus::GraphicsState clipped = g.Save();
      g.SetClip(&card);
      const float band_center = x + w * (0.1f + 0.85f * static_cast<float>(highlight));
      const Gdiplus::GraphicsState shine_state = g.Save();
      g.TranslateTransform(band_center, y + h * 0.5f);
      g.RotateTransform(-18.0f);
      const Gdiplus::Color shine_colors[3] = {
          argb(0, 0xFFFFFF), argb(static_cast<int>(135.0f * strength), 0xFFFFFF), argb(0, 0xFFFFFF)};
      Gdiplus::REAL shine_positions[3] = {0.0f, 0.5f, 1.0f};
      Gdiplus::LinearGradientBrush shine(Gdiplus::PointF(-L(34.0f), 0.0f),
                                         Gdiplus::PointF(L(34.0f), 0.0f), shine_colors[0],
                                         shine_colors[2]);
      shine.SetInterpolationColors(shine_colors, shine_positions, 3);
      g.FillRectangle(&shine, -L(34.0f), -h, L(68.0f), h * 2.0f);
      g.Restore(shine_state);

      Gdiplus::Pen glow(argb(static_cast<int>(255.0f * strength), 0xFFFFFF), L(2.6f));
      glow.SetLineJoin(Gdiplus::LineJoinRound);
      g.DrawPath(&glow, &card);
      Gdiplus::Pen gold(argb(static_cast<int>(230.0f * strength), 0xF59E0B), L(2.4f));
      gold.SetLineJoin(Gdiplus::LineJoinRound);
      g.DrawPath(&gold, &card);
      g.Restore(clipped);
    }
  }

  std::wstring caption = roll.settled ? L"抽取结果" : L"正在抽取";
  if (!roll.settled) {
    const int dots = static_cast<int>((elapsed / 260) % 4);
    for (int i = 0; i < dots; ++i) caption.push_back(L'.');
  }
  draw_text_centered(g, caption, x + w * 0.5f, y + L(22.0f), L(11.4f), Gdiplus::FontStyleBold,
                     roll.settled ? argb(255, 0x475569) : argb(255, theme::kMuted));

  const core::Student& shown = roll.settled ? roll.result : roll.candidate;
  const std::wstring name = platform::widen(shown.name);
  const std::wstring id = platform::widen(shown.id);
  draw_text_fit(g, name, Gdiplus::RectF(x + L(22.0f), y + L(35.0f), w - L(44.0f), L(38.0f)),
                L(27.0f), L(15.0f), Gdiplus::FontStyleBold, argb(255, 0x0F172A));
  draw_text_centered(g, L"编号 " + id, x + w * 0.5f, y + L(86.0f), L(12.0f),
                     Gdiplus::FontStyleRegular, argb(255, 0x64748B));
  draw_text_centered(g, roll.settled ? L"点击任意位置关闭" : L"点击任意位置取消", x + w * 0.5f,
                     y + L(114.0f), L(10.2f), Gdiplus::FontStyleRegular, argb(255, 0x94A3B8));

  if (roll.settled && highlight >= 1.0) {
    Gdiplus::Pen edge(argb(150, 0xE2E8F0), L(1.0f));
    g.DrawPath(&edge, &card);
  }
}

// ---------------------------------------------------------------------------
// WheelWindow 对外接口（转发到 Impl）
// ---------------------------------------------------------------------------

WheelWindow::WheelWindow(HINSTANCE instance, core::AppConfig& config, core::DrawSession& session,
                         std::mt19937& rng, Callbacks callbacks)
    : impl_(std::make_unique<Impl>(this, instance, config, session, rng, std::move(callbacks))) {}

WheelWindow::~WheelWindow() {
  if (impl_) {
    impl_->destroy();
  }
}

bool WheelWindow::create() {
  return impl_->create();
}

void WheelWindow::destroy() {
  if (impl_) {
    impl_->destroy();
  }
}

HWND WheelWindow::hwnd() const noexcept {
  return impl_ ? impl_->hwnd : nullptr;
}

POINT WheelWindow::ball_center() const noexcept {
  return impl_ ? impl_->ball_center : POINT{};
}

void WheelWindow::set_annotating(bool annotating) {
  if (!impl_) return;
  if (impl_->annotating == annotating) return;
  impl_->annotating = annotating;
  impl_->render();
}

bool WheelWindow::begin_roll() {
  return impl_ && impl_->begin_roll();
}

void WheelWindow::dismiss_roll() {
  if (impl_) impl_->dismiss_roll();
}

bool WheelWindow::roll_active() const noexcept {
  return impl_ && impl_->roll.active;
}

void WheelWindow::invalidate() {
  if (!impl_) {
    return;
  }
  // 设置里的“大小”可能已经变化：重新夹紧位置（避免放大后超出屏幕）再重绘。
  impl_->sync_scale_change();
  impl_->render();
}

bool WheelWindow::save_previews(const std::wstring& directory) {
  if (!impl_ || impl_->hwnd == nullptr) {
    return false;
  }
  Impl& d = *impl_;
  const auto save = [&](const wchar_t* file_name) {
    return d.canvas.save_png(directory + L"\\" + file_name);
  };
  bool ok = true;

  d.roll = Impl::RollState{};
  d.annotating = false;
  d.hover = Impl::Hit{};
  d.pressed = Impl::Hit{};
  d.ball_pressed = false;
  d.dragging_ball = false;
  d.phase = Impl::Phase::Collapsed;
  d.render();
  ok = save(L"wheel-collapsed.png") && ok;

  d.phase = Impl::Phase::Expanded;
  d.render();
  ok = save(L"wheel-expanded.png") && ok;

  d.annotating = true;
  d.hover = Impl::Hit{Impl::HitKind::Swatch, 1};
  d.render();
  ok = save(L"wheel-palette.png") && ok;

  // 跳字进行到约 1.5 秒：展示带省略号的“正在抽取”卡片。
  d.annotating = false;
  d.hover = Impl::Hit{};
  if (!d.session.remaining().empty()) {
    d.roll = Impl::RollState{};
    d.roll.active = true;
    d.roll.started_ms = d.now_ms() - 1500;
    double time = 0.0;
    double interval = 46.0;
    while (time + interval < static_cast<double>(kRollTotalMs - 160)) {
      time += interval;
      d.roll.switch_times_ms.push_back(static_cast<int>(time));
      interval *= 1.115;
    }
    d.roll.candidate = d.session.remaining().front();
    d.roll.next_switch = 0;
    while (d.roll.next_switch < d.roll.switch_times_ms.size() &&
           d.roll.switch_times_ms[d.roll.next_switch] <= 1500) {
      d.roll.candidate = d.pick_candidate(d.roll.candidate);
      ++d.roll.next_switch;
    }
    d.render();
    ok = save(L"wheel-rolling.png") && ok;

    // 抽中结果 + 0.6 秒高光中段（250ms）。
    d.roll = Impl::RollState{};
    d.roll.active = true;
    d.roll.settled = true;
    const std::uint64_t now = d.now_ms();
    d.roll.started_ms = now - 4000;
    d.roll.settled_ms = now - 250;
    d.roll.result = d.session.remaining().front();
    d.roll.candidate = d.roll.result;
    d.render();
    ok = save(L"wheel-result.png") && ok;
  }

  // 恢复初始状态（预览模式随后即退出）。
  d.roll = Impl::RollState{};
  d.annotating = false;
  d.hover = Impl::Hit{};
  d.pressed = Impl::Hit{};
  d.phase = Impl::Phase::Collapsed;
  d.render();
  d.sync_timer();
  return ok;
}

}  // namespace cw::ui
