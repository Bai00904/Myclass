#pragma once

#include <string>

namespace cw::platform {

struct AppPaths {
  std::wstring data_dir;   ///< %APPDATA%\ClassWheel
  std::wstring config_file;
  std::wstring roster_file;
  std::wstring log_dir;    ///< %LOCALAPPDATA%\ClassWheel\logs
  std::wstring log_file;
  std::wstring exe_path;
};

/// Resolve %APPDATA% / %LOCALAPPDATA% based paths (does not create directories yet).
[[nodiscard]] AppPaths resolve_app_paths();

/// Create data_dir / log_dir. Returns false and fills error when creation fails.
[[nodiscard]] bool ensure_app_directories(const AppPaths& paths, std::wstring& error);

}  // namespace cw::platform
