#include "platform/win32/win_util.h"

#include <shellscalingapi.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <vector>

namespace cw::platform {
namespace {

[[nodiscard]] std::wstring format_system_message(DWORD message_id) {
  wchar_t* buffer = nullptr;
  const DWORD length = FormatMessageW(
      FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
      nullptr, message_id, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), reinterpret_cast<wchar_t*>(&buffer),
      0, nullptr);
  std::wstring text;
  if (length != 0 && buffer != nullptr) {
    text.assign(buffer, length);
    while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n' || text.back() == L' ')) {
      text.pop_back();
    }
  }
  if (buffer != nullptr) {
    LocalFree(buffer);
  }
  return text;
}

}  // namespace

std::wstring widen(std::string_view utf8) {
  if (utf8.empty()) {
    return {};
  }
  int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(),
                                   static_cast<int>(utf8.size()), nullptr, 0);
  const DWORD flags = length > 0 ? MB_ERR_INVALID_CHARS : 0u;
  if (length <= 0) {
    length = MultiByteToWideChar(CP_UTF8, flags, utf8.data(), static_cast<int>(utf8.size()),
                                 nullptr, 0);
  }
  if (length <= 0) {
    return {};
  }
  std::wstring out(static_cast<std::size_t>(length), L'\0');
  MultiByteToWideChar(CP_UTF8, flags, utf8.data(), static_cast<int>(utf8.size()), out.data(), length);
  return out;
}

std::string narrow(std::wstring_view utf16) {
  if (utf16.empty()) {
    return {};
  }
  const int length = WideCharToMultiByte(CP_UTF8, 0, utf16.data(), static_cast<int>(utf16.size()),
                                         nullptr, 0, nullptr, nullptr);
  if (length <= 0) {
    return {};
  }
  std::string out(static_cast<std::size_t>(length), '\0');
  WideCharToMultiByte(CP_UTF8, 0, utf16.data(), static_cast<int>(utf16.size()), out.data(), length,
                      nullptr, nullptr);
  return out;
}

std::wstring trim_ws(std::wstring_view text) {
  const auto first = text.find_first_not_of(L" \t\r\n");
  if (first == std::wstring_view::npos) {
    return {};
  }
  const auto last = text.find_last_not_of(L" \t\r\n");
  return std::wstring(text.substr(first, last - first + 1));
}

std::wstring to_lower_ascii(std::wstring_view text) {
  std::wstring out(text);
  std::transform(out.begin(), out.end(), out.begin(), [](wchar_t ch) {
    return (ch >= L'A' && ch <= L'Z') ? static_cast<wchar_t>(ch - L'A' + L'a') : ch;
  });
  return out;
}

std::wstring base_name(std::wstring_view path) {
  const auto pos = path.find_last_of(L"\\/");
  if (pos == std::wstring_view::npos) {
    return std::wstring(path);
  }
  return std::wstring(path.substr(pos + 1));
}

std::wstring last_error_text(DWORD error_code) {
  std::wstring message = format_system_message(error_code);
  if (message.empty()) {
    message = L"未知错误";
  }
  return L"错误 " + std::to_wstring(error_code) + L"：" + message;
}

std::wstring hresult_text(HRESULT hr) {
  const DWORD code = static_cast<DWORD>(hr);
  std::wstring message = format_system_message(code);
  if (message.empty()) {
    message = L"未知 HRESULT";
  }
  wchar_t buffer[24]{};
  wsprintfW(buffer, L"0x%08lX：", code);
  return std::wstring(buffer) + message;
}

std::wstring module_file_path() {
  std::vector<wchar_t> buffer(1024);
  for (;;) {
    const DWORD length =
        GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length == 0) {
      return {};
    }
    if (length < buffer.size() - 1) {
      return std::wstring(buffer.data(), length);
    }
    if (buffer.size() >= 32768) {
      return std::wstring(buffer.data(), length);
    }
    buffer.resize(buffer.size() * 2);
  }
}

bool ensure_directory(const std::wstring& path) {
  if (path.empty()) {
    return false;
  }
  std::error_code ec;
  std::filesystem::create_directories(std::filesystem::path(path), ec);
  if (ec && !std::filesystem::is_directory(std::filesystem::path(path))) {
    return false;
  }
  return std::filesystem::is_directory(std::filesystem::path(path));
}

bool file_exists(const std::wstring& path) {
  const DWORD attributes = GetFileAttributesW(path.c_str());
  return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

double dpi_scale_at_point(POINT point) {
  const HMONITOR monitor = MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST);
  UINT dpi_x = 96;
  UINT dpi_y = 96;
  if (monitor != nullptr &&
      SUCCEEDED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpi_x, &dpi_y)) && dpi_x > 0) {
    return static_cast<double>(dpi_x) / 96.0;
  }
  const UINT system_dpi = GetDpiForSystem();
  return system_dpi > 0 ? static_cast<double>(system_dpi) / 96.0 : 1.0;
}

double dpi_scale_for_window(HWND window) {
  if (window != nullptr) {
    const UINT dpi = GetDpiForWindow(window);
    if (dpi > 0) {
      return static_cast<double>(dpi) / 96.0;
    }
  }
  return dpi_scale_at_point(POINT{0, 0});
}

const wchar_t* ui_font_family() {
  return L"Microsoft YaHei UI";
}

}  // namespace cw::platform
