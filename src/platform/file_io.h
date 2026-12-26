#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace cw::platform {

struct ReadTextResult {
  std::string data;
  std::wstring error;
  [[nodiscard]] bool ok() const noexcept { return error.empty(); }
};

/// 读取 UTF-8 文本文件（限制 64 MiB，避免误选超大文件拖垮进程）。
[[nodiscard]] ReadTextResult read_text_file(const std::wstring& path);

/// 同目录临时文件 + 原子替换；返回错误信息（无错误时返回 nullopt）。
[[nodiscard]] std::optional<std::wstring> write_text_file_atomic(const std::wstring& path,
                                                                  std::string_view data);

}  // namespace cw::platform
