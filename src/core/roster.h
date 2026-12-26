#pragma once

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace cw::core {

/// 一名可参与抽取的学生。id 在名单内唯一，weight 必须为正的有限数。
struct Student {
  std::string id;
  std::string name;
  double weight = 1.0;

  bool operator==(const Student&) const = default;
};

struct RosterProblem {
  std::size_t line = 0;  ///< 1 起的 CSV 行号；from_students 时为记录序号。
  std::string message;
};

/// 不可变值对象：只暴露只读视图，所有修改都要通过校验后的新值完成。
class Roster {
 public:
  Roster() = default;

  /// 校验并构造。错误会一次性全部返回，方便设置窗口提示。
  [[nodiscard]] static std::expected<Roster, std::vector<RosterProblem>> from_students(
      std::vector<Student> students);

  /// 解析 UTF-8 CSV（可带 BOM、表头、# 注释、引号字段）。列：编号,姓名,权重。
  [[nodiscard]] static std::expected<Roster, std::vector<RosterProblem>> from_csv(
      std::string_view csv);

  /// 生成带 UTF-8 BOM 的 CSV，便于 Windows 上的 Excel 正确识别中文。
  [[nodiscard]] std::string to_csv() const;

  [[nodiscard]] const std::vector<Student>& students() const noexcept { return students_; }
  [[nodiscard]] bool empty() const noexcept { return students_.empty(); }
  [[nodiscard]] std::size_t size() const noexcept { return students_.size(); }

 private:
  explicit Roster(std::vector<Student> students) : students_(std::move(students)) {}
  std::vector<Student> students_;
};

/// 解析权重文本：必须整体为数字、有限且大于 0。
[[nodiscard]] std::expected<double, std::string> parse_weight(std::string_view text);

[[nodiscard]] std::string trim_copy(std::string_view text);
[[nodiscard]] std::string_view trim_view(std::string_view text);

}  // namespace cw::core
