#pragma once

namespace cw::platform {

// 窗口类名（同一进程内的窗口之间、第二个实例唤起首个实例时使用）。
inline constexpr wchar_t kWheelWindowClass[] = L"ClassWheel.WheelWindow";
inline constexpr wchar_t kOverlayWindowClass[] = L"ClassWheel.AnnotationOverlay";
inline constexpr wchar_t kCatcherWindowClass[] = L"ClassWheel.DismissCatcher";
inline constexpr wchar_t kSettingsWindowClass[] = L"ClassWheel.SettingsWindow";

inline constexpr wchar_t kShowSettingsMessageName[] = L"ClassWheel.ShowSettingsMessage";

inline constexpr wchar_t kTrayIconTip[] = L"ClassWheel 课堂悬浮轮盘";

}  // namespace cw::platform
