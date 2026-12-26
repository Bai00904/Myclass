#include "platform/file_io.h"

#include <windows.h>

#include <algorithm>
#include <vector>

#include "platform/win32/unique_handle.h"
#include "platform/win32/win_util.h"

namespace cw::platform {
namespace {
constexpr std::size_t kMaxTextFileBytes = 64u * 1024u * 1024u;
}

ReadTextResult read_text_file(const std::wstring& path) {
  ReadTextResult result;
  UniqueKernelHandle file(CreateFileW(path.c_str(), GENERIC_READ,
                                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                       nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
  if (!file) {
    result.error = last_error_text(GetLastError());
    return result;
  }
  LARGE_INTEGER size{};
  if (!GetFileSizeEx(file.get(), &size)) {
    result.error = last_error_text(GetLastError());
    return result;
  }
  if (size.QuadPart < 0 || static_cast<unsigned long long>(size.QuadPart) > kMaxTextFileBytes) {
    result.error = L"文件过大（上限 64 MB）";
    return result;
  }
  result.data.resize(static_cast<std::size_t>(size.QuadPart));
  std::size_t offset = 0;
  while (offset < result.data.size()) {
    DWORD read = 0;
    const DWORD wanted = static_cast<DWORD>(std::min<std::size_t>(
        result.data.size() - offset, static_cast<std::size_t>(0x7FFFFFFF)));
    if (!ReadFile(file.get(), result.data.data() + offset, wanted, &read, nullptr)) {
      result.error = last_error_text(GetLastError());
      result.data.clear();
      return result;
    }
    if (read == 0) {
      break;
    }
    offset += read;
  }
  result.data.resize(offset);
  return result;
}

std::optional<std::wstring> write_text_file_atomic(const std::wstring& path,
                                                    std::string_view data) {
  const std::wstring temporary = path + L".tmp";
  {
    UniqueKernelHandle file(CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr,
                                         CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file) {
      return L"无法写入 " + temporary + L"：" + last_error_text(GetLastError());
    }
    std::size_t offset = 0;
    while (offset < data.size()) {
      DWORD written = 0;
      const DWORD wanted = static_cast<DWORD>(std::min<std::size_t>(
          data.size() - offset, static_cast<std::size_t>(0x7FFFFFFF)));
      if (!WriteFile(file.get(), data.data() + offset, wanted, &written, nullptr) || written == 0) {
        return L"写入 " + temporary + L" 失败：" + last_error_text(GetLastError());
      }
      offset += written;
    }
    if (!FlushFileBuffers(file.get())) {
      return L"刷新 " + temporary + L" 失败：" + last_error_text(GetLastError());
    }
  }
  if (!MoveFileExW(temporary.c_str(), path.c_str(),
                   MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    const std::wstring error = L"替换 " + path + L" 失败：" + last_error_text(GetLastError());
    DeleteFileW(temporary.c_str());
    return error;
  }
  return std::nullopt;
}

}  // namespace cw::platform
