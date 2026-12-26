#pragma once

#include <array>
#include <compare>
#include <optional>
#include <string>
#include <string_view>

namespace cw::core {

inline constexpr std::string_view kAppVersion = "1.0.0";

struct Version {
  int major = 0;
  int minor = 0;
  int patch = 0;

  auto operator<=>(const Version&) const = default;
  [[nodiscard]] std::string to_string() const;
};

/// 解析 "1.2.3" / "v1.2" / "1.2.3-beta.1" 之类的标签（忽略 -/+ 后缀）。
[[nodiscard]] std::optional<Version> parse_version(std::string_view text);

struct ReleaseInfo {
  std::string tag_name;
  std::string html_url;
};

/// 从 GitHub Releases API 的 JSON 中提取 tag_name 与 html_url。
/// 只做这两个顶层字符串字段的轻量解析，避免引入 JSON 第三方依赖。
[[nodiscard]] std::optional<ReleaseInfo> parse_release_json(std::string_view json);

enum class UpdateVerdict { newer, up_to_date, remote_older, unknown };
[[nodiscard]] UpdateVerdict compare_release(const Version& current, const ReleaseInfo& release);

}  // namespace cw::core
