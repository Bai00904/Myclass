#include "platform/logging.h"

#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>

namespace cw::platform {
namespace {

std::mutex g_mutex;
std::ofstream g_stream;
bool g_initialized = false;

[[nodiscard]] const char* level_label(LogLevel level) {
  switch (level) {
    case LogLevel::info: return "INFO";
    case LogLevel::warn: return "WARN";
    case LogLevel::error: return "ERROR";
  }
  return "INFO";
}

void rotate_if_needed(const std::wstring& path) {
  std::error_code ec;
  const auto size = std::filesystem::file_size(std::filesystem::path(path), ec);
  if (ec || size <= 2ull * 1024ull * 1024ull) {
    return;
  }
  const std::wstring previous = path + L".old";
  std::filesystem::remove(std::filesystem::path(previous), ec);
  std::filesystem::rename(std::filesystem::path(path), std::filesystem::path(previous), ec);
}

}  // namespace

void init_logging(const std::wstring& path) {
  std::scoped_lock lock(g_mutex);
  if (g_initialized) {
    return;
  }
  rotate_if_needed(path);
  g_stream.open(std::filesystem::path(path), std::ios::out | std::ios::app | std::ios::binary);
  if (g_stream.is_open()) {
    g_initialized = true;
  }
}

void shutdown_logging() {
  std::scoped_lock lock(g_mutex);
  if (g_stream.is_open()) {
    g_stream.flush();
    g_stream.close();
  }
  g_initialized = false;
}

void log_message(LogLevel level, std::string_view utf8_message) {
  SYSTEMTIME time{};
  GetLocalTime(&time);
  char timestamp[40]{};
  std::snprintf(timestamp, sizeof(timestamp), "%04u-%02u-%02u %02u:%02u:%02u.%03u", time.wYear,
                time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond, time.wMilliseconds);

  std::string line;
  line.reserve(utf8_message.size() + 64);
  line += timestamp;
  line += " [";
  line += level_label(level);
  line += "] ";
  line.append(utf8_message);
  line += "\n";

  std::scoped_lock lock(g_mutex);
  if (g_initialized && g_stream.is_open()) {
    g_stream.write(line.data(), static_cast<std::streamsize>(line.size()));
    g_stream.flush();
  }
  OutputDebugStringA(line.c_str());
}

}  // namespace cw::platform
