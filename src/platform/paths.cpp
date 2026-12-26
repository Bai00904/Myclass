#include "platform/paths.h"

#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#include <knownfolders.h>

#include <filesystem>
#include <memory>

#include "platform/win32/win_util.h"

namespace cw::platform {
namespace {

[[nodiscard]] std::wstring known_folder(REFKNOWNFOLDERID folder_id) {
  wchar_t* raw = nullptr;
  const HRESULT hr = SHGetKnownFolderPath(folder_id, KF_FLAG_DEFAULT, nullptr, &raw);
  std::wstring result;
  if (SUCCEEDED(hr) && raw != nullptr) {
    result = raw;
  }
  if (raw != nullptr) {
    CoTaskMemFree(raw);
  }
  return result;
}

[[nodiscard]] std::wstring append_dir(std::wstring base, const wchar_t* leaf) {
  if (!base.empty() && base.back() != L'\\' && base.back() != L'/') {
    base.push_back(L'\\');
  }
  base += leaf;
  return base;
}

}  // namespace

AppPaths resolve_app_paths() {
  AppPaths paths;
  paths.exe_path = module_file_path();

  // 便携模式：显式设置 CLASSWHEEL_DATA_DIR 后，配置、名单、日志全部放在该目录下，
  // 不触碰 %APPDATA%（适合 U 盘、绿色软件与隔离环境中的测试）。
  {
    wchar_t buffer[32768]{};
    const DWORD length = GetEnvironmentVariableW(L"CLASSWHEEL_DATA_DIR", buffer, 32768);
    if (length > 0 && length < 32768) {
      std::wstring dir(buffer, length);
      while (dir.size() > 1 && (dir.back() == L'\\' || dir.back() == L'/')) {
        dir.pop_back();
      }
      paths.data_dir = dir;
      paths.config_file = append_dir(dir, L"config.ini");
      paths.roster_file = append_dir(dir, L"roster.csv");
      paths.log_dir = append_dir(dir, L"logs");
      paths.log_file = append_dir(paths.log_dir, L"classwheel.log");
      return paths;
    }
  }

  std::wstring roaming = known_folder(FOLDERID_RoamingAppData);
  std::wstring local = known_folder(FOLDERID_LocalAppData);
  if (roaming.empty()) {
    wchar_t buffer[MAX_PATH]{};
    const DWORD n = GetEnvironmentVariableW(L"APPDATA", buffer, MAX_PATH);
    if (n > 0 && n < MAX_PATH) roaming.assign(buffer, n);
  }
  if (local.empty()) {
    wchar_t buffer[MAX_PATH]{};
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH);
    if (n > 0 && n < MAX_PATH) local.assign(buffer, n);
  }

  paths.data_dir = append_dir(roaming, L"ClassWheel");
  paths.config_file = append_dir(paths.data_dir, L"config.ini");
  paths.roster_file = append_dir(paths.data_dir, L"roster.csv");
  paths.log_dir = append_dir(append_dir(local, L"ClassWheel"), L"logs");
  paths.log_file = append_dir(paths.log_dir, L"classwheel.log");
  return paths;
}

bool ensure_app_directories(const AppPaths& paths, std::wstring& error) {
  if (!ensure_directory(paths.data_dir)) {
    error = L"无法创建数据目录：" + paths.data_dir;
    return false;
  }
  if (!ensure_directory(paths.log_dir)) {
    error = L"无法创建日志目录：" + paths.log_dir;
    return false;
  }
  return true;
}

}  // namespace cw::platform
