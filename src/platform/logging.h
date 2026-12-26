#pragma once

#include <string>
#include <string_view>

namespace cw::platform {

enum class LogLevel { info, warn, error };

/// 初始化文件日志（%LOCALAPPDATA%\ClassWheel\logs\classwheel.log，>2MB 时轮转一次）。
/// 任何失败都不会抛异常；日志不可用时退回 OutputDebugStringA。
void init_logging(const std::wstring& path);
void shutdown_logging();
void log_message(LogLevel level, std::string_view utf8_message);

inline void log_info(std::string_view message) { log_message(LogLevel::info, message); }
inline void log_warn(std::string_view message) { log_message(LogLevel::warn, message); }
inline void log_error(std::string_view message) { log_message(LogLevel::error, message); }

}  // namespace cw::platform
