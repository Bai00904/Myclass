#include "platform/autostart.h"

#include <windows.h>

#include "platform/win32/unique_handle.h"
#include "platform/win32/win_util.h"

namespace cw::platform {
namespace {
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kValueName[] = L"ClassWheel";
}  // namespace

bool autostart_enabled() {
  UniqueRegistryKey key;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_QUERY_VALUE, key.put()) != ERROR_SUCCESS) {
    return false;
  }
  DWORD type = 0;
  DWORD bytes = 0;
  const LONG status = RegQueryValueExW(key.get(), kValueName, nullptr, &type, nullptr, &bytes);
  return status == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && bytes > 0;
}

std::optional<std::wstring> set_autostart_enabled(bool enabled) {
  UniqueRegistryKey key;
  const LONG open_status =
      RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, key.put());
  if (open_status != ERROR_SUCCESS) {
    return L"无法打开当前用户的启动项注册表：" + last_error_text(static_cast<DWORD>(open_status));
  }

  if (!enabled) {
    const LONG status = RegDeleteValueW(key.get(), kValueName);
    if (status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND) {
      return std::nullopt;
    }
    return L"无法关闭开机自启动：" + last_error_text(static_cast<DWORD>(status));
  }

  const std::wstring exe = module_file_path();
  if (exe.empty()) {
    return L"无法获取 ClassWheel.exe 路径，未开启自启动";
  }
  const std::wstring command = L"\"" + exe + L"\" --autostart";
  const DWORD bytes = static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t));
  const LONG status = RegSetValueExW(key.get(), kValueName, 0, REG_SZ,
                                     reinterpret_cast<const BYTE*>(command.c_str()), bytes);
  if (status != ERROR_SUCCESS) {
    return L"无法开启开机自启动：" + last_error_text(static_cast<DWORD>(status));
  }
  return std::nullopt;
}

}  // namespace cw::platform
