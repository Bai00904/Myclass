#pragma once

#include <windows.h>

#include <string>
#include <string_view>

namespace cw::platform {

/// UTF-8 <-> UTF-16 helpers. All user-visible text in the app is UTF-16 at the Win32 boundary.
[[nodiscard]] std::wstring widen(std::string_view utf8);
[[nodiscard]] std::string narrow(std::wstring_view utf16);

[[nodiscard]] std::wstring trim_ws(std::wstring_view text);
[[nodiscard]] std::wstring to_lower_ascii(std::wstring_view text);
[[nodiscard]] std::wstring base_name(std::wstring_view path);

/// "错误 123：..." / "0x80004005：..." —— 带上下文的错误描述，方便日志排查。
[[nodiscard]] std::wstring last_error_text(DWORD error_code);
[[nodiscard]] std::wstring hresult_text(HRESULT hr);

[[nodiscard]] std::wstring module_file_path();
[[nodiscard]] bool ensure_directory(const std::wstring& path);
[[nodiscard]] bool file_exists(const std::wstring& path);

/// Per-monitor DPI scale (1.0 == 96 DPI). Falls back to 96 on older systems.
[[nodiscard]] double dpi_scale_at_point(POINT point);
[[nodiscard]] double dpi_scale_for_window(HWND window);

[[nodiscard]] const wchar_t* ui_font_family();

}  // namespace cw::platform
