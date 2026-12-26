#pragma once

#include <optional>
#include <string>

namespace cw::platform {

/// HKCU\Software\Microsoft\Windows\CurrentVersion\Run 中的 ClassWheel 值。
[[nodiscard]] bool autostart_enabled();

/// 返回错误信息（无错误时为 nullopt）。仅写当前用户注册表项，无需管理员权限。
[[nodiscard]] std::optional<std::wstring> set_autostart_enabled(bool enabled);

}  // namespace cw::platform
