#include "core/roster.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <utility>

namespace cw::core {
namespace {

struct RawRecord {
  std::size_t line = 0;
  std::vector<std::string> fields;
};

[[nodiscard]] bool is_blank(std::string_view text) {
  return text.find_first_not_of(" \t\r\n") == std::string_view::npos;
}

/// 小型 RFC 4180 风格解析器：支持引号、引号内逗号/换行、双引号转义。
[[nodiscard]] std::vector<RawRecord> split_records(std::string_view text,
                                                   std::vector<RosterProblem>& problems) {
  std::vector<RawRecord> records;
  std::vector<std::string> fields;
  std::string field;
  bool in_quotes = false;
  bool record_touched = false;
  std::size_t line = 1;
  std::size_t record_line = 1;

  const auto finish_field = [&] {
    fields.push_back(std::move(field));
    field.clear();
  };
  const auto finish_record = [&] {
    if (record_touched || !field.empty() || !fields.empty()) {
      finish_field();
      records.push_back(RawRecord{record_line, std::move(fields)});
      fields.clear();
    }
    record_touched = false;
  };

  std::size_t i = 0;
  while (i < text.size()) {
    const char c = text[i];
    if (in_quotes) {
      if (c == '"') {
        if (i + 1 < text.size() && text[i + 1] == '"') {
          field.push_back('"');
          i += 2;
          continue;
        }
        in_quotes = false;
        ++i;
        continue;
      }
      if (c == '\n') {
        ++line;
      }
      field.push_back(c);
      ++i;
      continue;
    }

    if (c == '"' && field.empty()) {
      in_quotes = true;
      record_touched = true;
      ++i;
      continue;
    }
    if (c == ',') {
      record_touched = true;
      finish_field();
      ++i;
      continue;
    }
    if (c == '\r' || c == '\n') {
      finish_record();
      if (c == '\r' && i + 1 < text.size() && text[i + 1] == '\n') {
        ++i;
      }
      ++i;
      ++line;
      record_line = line;
      continue;
    }
    record_touched = true;
    field.push_back(c);
    ++i;
  }

  if (in_quotes) {
    problems.push_back(RosterProblem{record_line, "引号未闭合"});
  }
  finish_record();
  return records;
}

[[nodiscard]] bool needs_quotes(std::string_view field) {
  return field.find_first_of(",\"\r\n") != std::string_view::npos;
}

[[nodiscard]] std::string quote_field(std::string_view field) {
  if (!needs_quotes(field)) {
    return std::string(field);
  }
  std::string out;
  out.reserve(field.size() + 2);
  out.push_back('"');
  for (const char c : field) {
    if (c == '"') {
      out.push_back('"');
    }
    out.push_back(c);
  }
  out.push_back('"');
  return out;
}

[[nodiscard]] std::string format_weight(double weight) {
  char buffer[48]{};
  const auto result = std::to_chars(buffer, buffer + sizeof(buffer), weight,
                                    std::chars_format::general);
  if (result.ec == std::errc{}) {
    return std::string(buffer, result.ptr);
  }
  return "1";
}

[[nodiscard]] std::vector<RosterProblem> validate_students(
    const std::vector<Student>& students) {
  std::vector<RosterProblem> problems;
  std::unordered_map<std::string, std::size_t> first_seen;
  for (std::size_t i = 0; i < students.size(); ++i) {
    const Student& s = students[i];
    const std::size_t row = i + 1;
    if (trim_view(s.id).empty()) {
      problems.push_back(RosterProblem{row, "编号不能为空"});
    }
    if (trim_view(s.name).empty()) {
      problems.push_back(RosterProblem{row, "姓名不能为空"});
    }
    if (!std::isfinite(s.weight) || s.weight <= 0.0) {
      problems.push_back(RosterProblem{row, "权重必须是大于 0 的有限数字"});
    }
    if (!s.id.empty()) {
      const auto [it, inserted] = first_seen.emplace(s.id, i);
      if (!inserted) {
        problems.push_back(RosterProblem{
            row, "编号重复：" + s.id + "（首次出现在第 " + std::to_string(it->second + 1) + " 条）"});
      }
    }
  }
  return problems;
}

}  // namespace

std::string_view trim_view(std::string_view text) {
  const auto first = text.find_first_not_of(" \t\r\n");
  if (first == std::string_view::npos) {
    return {};
  }
  const auto last = text.find_last_not_of(" \t\r\n");
  return text.substr(first, last - first + 1);
}

std::string trim_copy(std::string_view text) {
  return std::string(trim_view(text));
}

std::expected<double, std::string> parse_weight(std::string_view text) {
  const std::string_view t = trim_view(text);
  if (t.empty()) {
    return std::unexpected(std::string("权重不能为空"));
  }
  double value = 0.0;
  const auto result = std::from_chars(t.data(), t.data() + t.size(), value,
                                      std::chars_format::general);
  if (result.ec != std::errc{} || result.ptr != t.data() + t.size()) {
    return std::unexpected(std::string("权重必须是数字，例如 1、1.5"));
  }
  if (!std::isfinite(value) || value <= 0.0) {
    return std::unexpected(std::string("权重必须大于 0"));
  }
  if (value > 1'000'000'000.0) {
    return std::unexpected(std::string("权重过大（上限 1,000,000,000）"));
  }
  return value;
}

std::expected<Roster, std::vector<RosterProblem>> Roster::from_students(
    std::vector<Student> students) {
  auto problems = validate_students(students);
  if (!problems.empty()) {
    return std::unexpected(std::move(problems));
  }
  return Roster(std::move(students));
}

std::expected<Roster, std::vector<RosterProblem>> Roster::from_csv(std::string_view csv) {
  constexpr std::string_view kBom = "\xEF\xBB\xBF";
  if (csv.starts_with(kBom)) {
    csv.remove_prefix(kBom.size());
  }

  std::vector<RosterProblem> problems;
  const std::vector<RawRecord> records = split_records(csv, problems);
  if (!problems.empty()) {
    return std::unexpected(std::move(problems));
  }

  std::vector<Student> students;
  std::unordered_map<std::string, std::size_t> first_line;
  bool header_consumed = false;

  for (const RawRecord& record : records) {
    if (record.fields.empty()) {
      continue;
    }
    const std::string_view first = trim_view(record.fields[0]);
    if (is_blank(first)) {
      // 空行，或仅含空白的行。
      bool all_blank = true;
      for (const auto& f : record.fields) {
        if (!is_blank(f)) {
          all_blank = false;
          break;
        }
      }
      if (all_blank) {
        continue;
      }
    }
    if (!first.empty() && first.front() == '#') {
      continue;  // 以 # 开头的注释行
    }
    if (!header_consumed) {
      header_consumed = true;
      std::string lowered(first);
      std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                     [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
      if (lowered == "id" || first == "编号") {
        if (record.fields.size() != 3) {
          problems.push_back(RosterProblem{record.line, "表头应为 3 列：编号,姓名,权重"});
          return std::unexpected(std::move(problems));
        }
        continue;
      }
    }

    if (record.fields.size() != 3) {
      problems.push_back(RosterProblem{
          record.line, "应为 3 列（编号,姓名,权重），实际为 " +
                           std::to_string(record.fields.size()) + " 列"});
      continue;
    }

    Student student;
    student.id = trim_copy(record.fields[0]);
    student.name = trim_copy(record.fields[1]);
    bool row_ok = true;
    if (student.id.empty()) {
      problems.push_back(RosterProblem{record.line, "编号不能为空"});
      row_ok = false;
    }
    if (student.name.empty()) {
      problems.push_back(RosterProblem{record.line, "姓名不能为空"});
      row_ok = false;
    }
    const auto weight = parse_weight(record.fields[2]);
    if (!weight) {
      problems.push_back(RosterProblem{record.line, weight.error()});
      row_ok = false;
    } else {
      student.weight = *weight;
    }
    if (!student.id.empty()) {
      const auto [it, inserted] = first_line.emplace(student.id, record.line);
      if (!inserted) {
        problems.push_back(RosterProblem{
            record.line, "编号重复：" + student.id + "（首次出现在第 " + std::to_string(it->second) + " 行）"});
        row_ok = false;
      }
    }
    if (row_ok) {
      students.push_back(std::move(student));
    }
  }

  if (!problems.empty()) {
    return std::unexpected(std::move(problems));
  }
  return Roster(std::move(students));
}

std::string Roster::to_csv() const {
  std::string out = "\xEF\xBB\xBF编号,姓名,权重\r\n";
  for (const Student& s : students_) {
    out += quote_field(s.id);
    out.push_back(',');
    out += quote_field(s.name);
    out.push_back(',');
    out += format_weight(s.weight);
    out += "\r\n";
  }
  return out;
}

}  // namespace cw::core
