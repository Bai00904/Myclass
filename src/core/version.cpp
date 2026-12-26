#include "core/version.h"

#include <charconv>
#include <cstdint>
#include <limits>

#include "core/roster.h"

namespace cw::core {
namespace {

[[nodiscard]] bool is_hex_digit(char c) {
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

[[nodiscard]] std::optional<std::uint32_t> parse_hex4(std::string_view text) {
  std::uint32_t value = 0;
  const auto result = std::from_chars(text.data(), text.data() + text.size(), value, 16);
  if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
    return std::nullopt;
  }
  return value;
}

void append_utf8(std::string& out, std::uint32_t cp) {
  if (cp <= 0x7F) {
    out.push_back(static_cast<char>(cp));
  } else if (cp <= 0x7FF) {
    out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp <= 0xFFFF) {
    out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

/// 在 JSON 文本中查找 "key": "..." 的字符串值（处理常见转义）。
[[nodiscard]] std::optional<std::string> find_json_string(std::string_view json,
                                                          std::string_view key) {
  std::string needle;
  needle.reserve(key.size() + 2);
  needle.push_back('"');
  needle += key;
  needle.push_back('"');

  std::size_t search_from = 0;
  while (search_from < json.size()) {
    const std::size_t pos = json.find(needle, search_from);
    if (pos == std::string_view::npos) {
      return std::nullopt;
    }
    search_from = pos + needle.size();

    std::size_t i = pos + needle.size();
    while (i < json.size() && (json[i] == ' ' || json[i] == '\t' || json[i] == '\r' ||
                               json[i] == '\n')) {
      ++i;
    }
    if (i >= json.size() || json[i] != ':') {
      continue;
    }
    ++i;
    while (i < json.size() && (json[i] == ' ' || json[i] == '\t' || json[i] == '\r' ||
                               json[i] == '\n')) {
      ++i;
    }
    if (i >= json.size() || json[i] != '"') {
      return std::nullopt;
    }
    ++i;
    std::string value;
    bool closed = false;
    while (i < json.size()) {
      const char c = json[i++];
      if (c == '"') {
        closed = true;
        break;
      }
      if (c == '\\') {
        if (i >= json.size()) {
          return std::nullopt;
        }
        const char escape = json[i++];
        switch (escape) {
          case '"': value.push_back('"'); break;
          case '\\': value.push_back('\\'); break;
          case '/': value.push_back('/'); break;
          case 'b': value.push_back('\b'); break;
          case 'f': value.push_back('\f'); break;
          case 'n': value.push_back('\n'); break;
          case 'r': value.push_back('\r'); break;
          case 't': value.push_back('\t'); break;
          case 'u': {
            if (i + 4 > json.size()) {
              return std::nullopt;
            }
            const auto cp = parse_hex4(json.substr(i, 4));
            if (!cp) {
              return std::nullopt;
            }
            i += 4;
            std::uint32_t code_point = *cp;
            if (code_point >= 0xD800 && code_point <= 0xDBFF && i + 6 <= json.size() &&
                json.substr(i, 2) == "\\u") {
              const auto low = parse_hex4(json.substr(i + 2, 4));
              if (low && *low >= 0xDC00 && *low <= 0xDFFF) {
                code_point = 0x10000 + ((code_point - 0xD800) << 10) + (*low - 0xDC00);
                i += 6;
              }
            }
            append_utf8(value, code_point);
            break;
          }
          default:
            return std::nullopt;
        }
      } else {
        value.push_back(c);
      }
    }
    if (!closed) {
      return std::nullopt;
    }
    return value;
  }
  return std::nullopt;
}

}  // namespace

std::string Version::to_string() const {
  return std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(patch);
}

std::optional<Version> parse_version(std::string_view text) {
  text = trim_view(text);
  if (!text.empty() && (text.front() == 'v' || text.front() == 'V')) {
    text.remove_prefix(1);
  }
  if (text.empty()) {
    return std::nullopt;
  }

  std::size_t end = 0;
  while (end < text.size() && text[end] != '-' && text[end] != '+' && text[end] != ' ') {
    ++end;
  }
  const std::string_view core = text.substr(0, end);
  if (core.empty() || core.back() == '.') {
    return std::nullopt;
  }

  std::array<int, 3> parts{0, 0, 0};
  int count = 0;
  std::size_t start = 0;
  while (start <= core.size()) {
    if (count >= 3) {
      return std::nullopt;
    }
    const std::size_t dot = core.find('.', start);
    const std::string_view part = dot == std::string_view::npos
                                      ? core.substr(start)
                                      : core.substr(start, dot - start);
    if (part.empty() || part.size() > 9) {
      return std::nullopt;
    }
    int value = 0;
    const auto result = std::from_chars(part.data(), part.data() + part.size(), value);
    if (result.ec != std::errc{} || result.ptr != part.data() + part.size() || value < 0) {
      return std::nullopt;
    }
    parts[static_cast<std::size_t>(count)] = value;
    ++count;
    if (dot == std::string_view::npos) {
      break;
    }
    start = dot + 1;
  }
  if (count == 0) {
    return std::nullopt;
  }
  return Version{parts[0], parts[1], parts[2]};
}

std::optional<ReleaseInfo> parse_release_json(std::string_view json) {
  const auto tag = find_json_string(json, "tag_name");
  if (!tag || tag->empty()) {
    return std::nullopt;
  }
  ReleaseInfo info;
  info.tag_name = *tag;
  if (const auto url = find_json_string(json, "html_url")) {
    info.html_url = *url;
  }
  return info;
}

UpdateVerdict compare_release(const Version& current, const ReleaseInfo& release) {
  const auto remote = parse_version(release.tag_name);
  if (!remote) {
    return UpdateVerdict::unknown;
  }
  if (*remote > current) {
    return UpdateVerdict::newer;
  }
  if (*remote == current) {
    return UpdateVerdict::up_to_date;
  }
  return UpdateVerdict::remote_older;
}

}  // namespace cw::core
