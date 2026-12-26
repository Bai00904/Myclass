#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

#include "core/animation.h"
#include "core/annotation.h"
#include "core/config.h"
#include "core/draw_session.h"
#include "core/easing.h"
#include "core/roster.h"
#include "core/version.h"
#include "test_framework.h"

namespace {
using namespace cw::core;

std::vector<Student> sample_students() {
  return {{"20250101", "陈思远", 1.0},
          {"20250102", "林晓彤", 1.0},
          {"20250103", "周子涵", 1.0},
          {"20250104", "吴雨桐", 1.0},
          {"20250105", "王浩然", 1.0}};
}

CW_TEST(roster_parses_valid_csv_with_bom_comments_and_quotes) {
  const std::string csv =
      "\xEF\xBB\xBF"
      "# 示例班级\n"
      "编号,姓名,权重\r\n"
      "20250101,陈思远,1\r\n"
      "20250102,\"李,四\",1.5\n"
      "20250103,\"王\"\"五\"\"\",2\n"
      "\r\n"
      "# 尾部注释\n";
  const auto parsed = Roster::from_csv(csv);
  CW_CHECK(parsed.has_value());
  const auto& students = parsed->students();
  CW_CHECK_EQ(students.size(), std::size_t{3});
  CW_CHECK_EQ(students[0].name, std::string("陈思远"));
  CW_CHECK_EQ(students[1].name, std::string("李,四"));
  CW_CHECK_EQ(students[1].weight, 1.5);
  CW_CHECK_EQ(students[2].name, std::string("王\"五\""));
  CW_CHECK_EQ(students[2].weight, 2.0);

  // to_csv -> from_csv 必须可逆。
  const std::string written = parsed->to_csv();
  CW_CHECK(written.starts_with("\xEF\xBB\xBF编号,姓名,权重"));
  const auto again = Roster::from_csv(written);
  CW_CHECK(again.has_value());
  CW_CHECK(again->students() == students);

  // 换行/逗号字段也能经过 Excel 风格引号往返。
  std::vector<Student> odd{{"A1", "多行\n姓名", 1.0}, {"A2", "带,逗号", 3.0}};
  const auto odd_roster = Roster::from_students(odd);
  CW_CHECK(odd_roster.has_value());
  const auto odd_again = Roster::from_csv(odd_roster->to_csv());
  CW_CHECK(odd_again.has_value());
  CW_CHECK(odd_again->students() == odd);
}

CW_TEST(roster_reports_all_csv_problems_with_line_numbers) {
  const std::string csv =
      "编号,姓名,权重\n"
      "1,张三,1\n"
      "1,李四,2\n"
      ",空编号,1\n"
      "3,负权重,-1\n"
      "4,少一列\n"
      "5,零权重,0\n"
      "6,坏数字,abc\n"
      "7,正常的,2.5\n";
  const auto parsed = Roster::from_csv(csv);
  CW_CHECK(!parsed.has_value());
  const auto& problems = parsed.error();
  CW_CHECK(problems.size() >= 6);
  CW_CHECK_EQ(problems[0].line, std::size_t{3});
  CW_CHECK(problems[0].message.find("编号重复") != std::string::npos);
  bool has_empty_id = false;
  bool has_columns = false;
  bool has_weight = false;
  for (const auto& p : problems) {
    if (p.message.find("编号不能为空") != std::string::npos) has_empty_id = true;
    if (p.message.find("3 列") != std::string::npos) has_columns = true;
    if (p.message.find("权重") != std::string::npos) has_weight = true;
  }
  CW_CHECK(has_empty_id);
  CW_CHECK(has_columns);
  CW_CHECK(has_weight);
}

CW_TEST(roster_header_only_is_empty_and_unterminated_quote_is_rejected) {
  const auto empty = Roster::from_csv("id,name,weight\n");
  CW_CHECK(empty.has_value());
  CW_CHECK(empty->empty());

  const auto broken = Roster::from_csv("编号,姓名,权重\n1,\"没有闭合,1\n");
  CW_CHECK(!broken.has_value());
  CW_CHECK(broken.error().front().message.find("引号未闭合") != std::string::npos);
}

CW_TEST(roster_from_students_validates_fields_and_duplicates) {
  auto ok = Roster::from_students({{"1", "甲", 1.0}, {"2", "乙", 2.0}});
  CW_CHECK(ok.has_value());
  auto bad = Roster::from_students({{"", "甲", 1.0}, {"1", "  ", 0.0}, {"1", "乙", 2.0}});
  CW_CHECK(!bad.has_value());
  CW_CHECK(bad.error().size() >= 3);
}

CW_TEST(parse_weight_handles_boundaries) {
  CW_CHECK(parse_weight(" 1.5 ").has_value());
  CW_CHECK_EQ(*parse_weight("2"), 2.0);
  CW_CHECK(!parse_weight("").has_value());
  CW_CHECK(!parse_weight("0").has_value());
  CW_CHECK(!parse_weight("-3").has_value());
  CW_CHECK(!parse_weight("abc").has_value());
  CW_CHECK(!parse_weight("1.2.3").has_value());
  CW_CHECK(!parse_weight("nan").has_value());
  CW_CHECK(!parse_weight("inf").has_value());
}

CW_TEST(draw_session_draws_each_student_once_and_then_exhausts) {
  const auto students = sample_students();
  DrawSession session(students);
  std::mt19937 rng(20250101u);
  std::vector<std::string> drawn;
  for (std::size_t i = 0; i < students.size(); ++i) {
    auto pick = session.draw(rng);
    CW_CHECK(pick.has_value());
    drawn.push_back(pick->id);
    CW_CHECK_EQ(session.remaining_count(), students.size() - i - 1);
  }
  CW_CHECK(!session.draw(rng).has_value());
  CW_CHECK(session.empty());
  std::sort(drawn.begin(), drawn.end());
  std::vector<std::string> expected;
  for (const auto& s : students) expected.push_back(s.id);
  std::sort(expected.begin(), expected.end());
  CW_CHECK(drawn == expected);

  session.reset();
  CW_CHECK_EQ(session.remaining_count(), students.size());
  CW_CHECK(session.remaining() == students);
}

CW_TEST(draw_session_respects_weights_and_is_seed_reproducible) {
  const std::vector<Student> students{{"A", "甲", 1.0}, {"B", "乙", 3.0}};
  std::mt19937 rng(123456u);
  int count_b = 0;
  constexpr int kTrials = 20000;
  for (int i = 0; i < kTrials; ++i) {
    DrawSession session(students);
    const auto pick = session.draw(rng);
    CW_CHECK(pick.has_value());
    if (pick->id == "B") ++count_b;
  }
  // 期望 0.75 * 20000 = 15000；允许 ±300 的固定种子统计波动。
  CW_CHECK(count_b > 14700 && count_b < 15300);

  std::mt19937 rng_a(7u);
  std::mt19937 rng_b(7u);
  DrawSession first(students);
  DrawSession second(students);
  for (int i = 0; i < 5; ++i) {
    first.reset();
    second.reset();
    CW_CHECK(first.draw(rng_a) == second.draw(rng_b));
  }
}

CW_TEST(draw_session_zero_weights_are_never_selected) {
  const std::vector<Student> students{{"A", "甲", 0.0}, {"B", "乙", 2.0}, {"C", "丙", 0.0}};
  std::mt19937 rng(99u);
  DrawSession session(students);
  for (int i = 0; i < 100; ++i) {
    auto pick = session.draw(rng);
    CW_CHECK(pick.has_value());
    CW_CHECK_EQ(pick->id, std::string("B"));
    CW_CHECK(!session.draw(rng).has_value());
    session.reset();
  }
}

CW_TEST(annotation_undo_restores_strokes_and_clear) {
  AnnotationDocument doc;
  CW_CHECK(doc.empty());
  CW_CHECK(!doc.can_undo());
  CW_CHECK(!doc.undo());

  auto make_stroke = [](double x) {
    Stroke s;
    s.points = {{x, 1.0}, {x + 1.0, 2.0}};
    return s;
  };
  doc.add_stroke(make_stroke(1));
  doc.add_stroke(make_stroke(2));
  doc.add_stroke(make_stroke(3));
  CW_CHECK_EQ(doc.strokes().size(), std::size_t{3});
  CW_CHECK_EQ(doc.undo_depth(), std::size_t{3});

  doc.clear();
  CW_CHECK(doc.empty());
  CW_CHECK_EQ(doc.undo_depth(), std::size_t{4});
  CW_CHECK(doc.undo());
  CW_CHECK_EQ(doc.strokes().size(), std::size_t{3});
  CW_CHECK(doc.strokes().front().points.front().x == 1.0);

  CW_CHECK(doc.undo());
  CW_CHECK_EQ(doc.strokes().size(), std::size_t{2});
  CW_CHECK(doc.undo());
  CW_CHECK_EQ(doc.strokes().size(), std::size_t{1});
  CW_CHECK(doc.undo());
  CW_CHECK(doc.empty());
  CW_CHECK(!doc.can_undo());

  // 空清屏不应产生可撤销步骤。
  doc.clear();
  CW_CHECK(!doc.can_undo());
  doc.add_stroke(Stroke{});
  CW_CHECK(doc.empty());
}

CW_TEST(annotation_history_is_bounded) {
  AnnotationDocument doc;
  for (std::size_t i = 0; i < AnnotationDocument::kMaxUndoDepth + 10; ++i) {
    Stroke s;
    s.points = {{static_cast<double>(i), 0.0}};
    doc.add_stroke(s);
  }
  CW_CHECK_EQ(doc.undo_depth(), AnnotationDocument::kMaxUndoDepth);
  std::size_t undone = 0;
  while (doc.undo()) ++undone;
  CW_CHECK_EQ(undone, AnnotationDocument::kMaxUndoDepth);
  CW_CHECK_EQ(doc.strokes().size(), std::size_t{10});
}

CW_TEST(config_roundtrip_and_defaults) {
  AppConfig cfg = default_config();
  CW_CHECK(cfg.palette.size() == 6);
  CW_CHECK_EQ(cfg.active_color, 0);
  CW_CHECK_EQ(cfg.active_width, 1);
  CW_CHECK_EQ(cfg.wheel_scale, 0.5);
  cfg.palette[2] = 0x123ABC;
  cfg.pen_widths[0] = 3.25;
  cfg.ball_center = std::pair<int, int>{-1720, 480};
  cfg.confirm_end_class = false;
  cfg.active_color = 4;
  cfg.active_width = 2;
  cfg.wheel_scale = 0.75;

  const auto parsed = parse_config(serialize_config(cfg));
  CW_CHECK(parsed.warnings.empty());
  CW_CHECK(parsed.config == cfg);
}

CW_TEST(config_parser_is_tolerant_and_reports_warnings) {
  const std::string text =
      "# comment\n"
      "palette.0=#00ff00\n"
      "palette.1=oops\n"
      "pen.width.0=99\n"
      "pen.width.1=4\n"
      "pen.width=2\n"
      "pen.color=9\n"
      "ball.x=12\n"
      "confirm.end_class=nope\n"
      "wheel.scale=2.0\n"
      "unknown.key=1\n"
      "update.endpoint=https://example.com/a?b=c\n"
      "line without equals\n";
  const auto parsed = parse_config(text);
  CW_CHECK_EQ(parsed.config.palette[0], std::uint32_t{0x00FF00});
  CW_CHECK_EQ(parsed.config.palette[1], std::uint32_t{0xFFFFFF});
  CW_CHECK_EQ(parsed.config.pen_widths[0], 2.5);
  CW_CHECK_EQ(parsed.config.pen_widths[1], 4.0);
  CW_CHECK_EQ(parsed.config.active_width, 2);
  CW_CHECK_EQ(parsed.config.active_color, 0);
  CW_CHECK(!parsed.config.ball_center.has_value());
  CW_CHECK(parsed.config.confirm_end_class);
  CW_CHECK_EQ(parsed.config.wheel_scale, 0.5);
  CW_CHECK(parsed.warnings.size() >= 8);
}

CW_TEST(version_parsing_and_comparison) {
  const auto v = parse_version("v1.2.3");
  CW_CHECK(v.has_value());
  CW_CHECK_EQ(v->major, 1);
  CW_CHECK_EQ(v->minor, 2);
  CW_CHECK_EQ(v->patch, 3);
  CW_CHECK_EQ(v->to_string(), std::string("1.2.3"));
  CW_CHECK(parse_version("2") == Version{2, 0, 0});
  CW_CHECK(parse_version("1.4") == Version{1, 4, 0});
  CW_CHECK(parse_version("1.2.3-beta.1+build").has_value());
  CW_CHECK(!parse_version("").has_value());
  CW_CHECK(!parse_version("v").has_value());
  CW_CHECK(!parse_version("1.2.3.4").has_value());
  CW_CHECK(!parse_version("1..2").has_value());
  CW_CHECK(!parse_version("abc").has_value());
  CW_CHECK(!parse_version("1.2.x").has_value());

  CW_CHECK(compare_release(Version{1, 0, 0}, ReleaseInfo{"v1.0.1", ""}) == UpdateVerdict::newer);
  CW_CHECK(compare_release(Version{1, 0, 0}, ReleaseInfo{"v1.0.0", ""}) == UpdateVerdict::up_to_date);
  CW_CHECK(compare_release(Version{1, 2, 0}, ReleaseInfo{"v1.0.9", ""}) == UpdateVerdict::remote_older);
  CW_CHECK(compare_release(Version{1, 0, 0}, ReleaseInfo{"nightly", ""}) == UpdateVerdict::unknown);
}

CW_TEST(release_json_extraction) {
  const std::string json =
      R"({"url":"https://api.github.com/repos/a/b/releases/1","html_url":"https:\/\/github.com\/a\/b\/releases\/tag\/v1.2.0","tag_name":"v1.2.0","name":"Release \"v1.2.0\"","body":"..."})";
  const auto info = parse_release_json(json);
  CW_CHECK(info.has_value());
  CW_CHECK_EQ(info->tag_name, std::string("v1.2.0"));
  CW_CHECK_EQ(info->html_url, std::string("https://github.com/a/b/releases/tag/v1.2.0"));
  CW_CHECK(!parse_release_json(R"({"name":"no tag"})").has_value());
  CW_CHECK(!parse_release_json("").has_value());
  CW_CHECK(!parse_release_json(R"({"tag_name": 12})").has_value());
}

CW_TEST(easing_endpoints_and_range) {
  using namespace cw::core;
  CW_CHECK_EQ(ease_out_cubic(0.0), 0.0);
  CW_CHECK_EQ(ease_out_cubic(1.0), 1.0);
  CW_CHECK_EQ(ease_in_cubic(0.0), 0.0);
  CW_CHECK_EQ(ease_in_cubic(1.0), 1.0);
  CW_CHECK_EQ(ease_in_out_cubic(0.0), 0.0);
  CW_CHECK_EQ(ease_in_out_cubic(1.0), 1.0);
  CW_CHECK(std::abs(ease_out_back(0.0)) < 1e-12);
  CW_CHECK(std::abs(ease_out_back(1.0) - 1.0) < 1e-12);
  CW_CHECK(ease_out_back(0.5) > 1.0);  // 回弹点
  CW_CHECK(ease_in_back(0.3) < 0.0);   // 反向蓄力点
  CW_CHECK(std::abs(ease_in_back(1.0) - 1.0) < 1e-12);
  CW_CHECK(ease_out_cubic(0.4) > 0.4);  // 缓出
  CW_CHECK(ease_in_cubic(0.4) < 0.4);   // 缓入
  CW_CHECK_EQ(clamp01(-1.0), 0.0);
  CW_CHECK_EQ(clamp01(2.0), 1.0);
  CW_CHECK_EQ(lerp(2.0, 6.0, 0.25), 3.0);
}

CW_TEST(animation_sequence_is_clockwise_open_and_counterclockwise_close) {
  const UnfoldTiming timing;
  const auto opening = opening_order();
  const auto closing = closing_order();
  CW_CHECK((opening == std::array<int, 6>{0, 1, 2, 3, 4, 5}));
  CW_CHECK((closing == std::array<int, 6>{0, 5, 4, 3, 2, 1}));

  for (int i = 0; i < kActionCount; ++i) {
    CW_CHECK_EQ(open_delay_ms(opening[static_cast<std::size_t>(i)], timing),
                i * timing.stagger_ms);
    CW_CHECK_EQ(close_delay_ms(closing[static_cast<std::size_t>(i)], timing),
                i * timing.close_stagger_ms);
  }
  // 顶部的“抽取学号”最先；收起时最后启动的是右上角的“批注”。
  CW_CHECK_EQ(open_delay_ms(0, timing), 0);
  CW_CHECK_EQ(close_delay_ms(0, timing), 0);
  CW_CHECK(close_delay_ms(1, timing) == 5 * timing.close_stagger_ms);
  CW_CHECK(close_delay_ms(5, timing) == timing.close_stagger_ms);

  const int open_total = total_duration_ms(true, timing);
  const int close_total = total_duration_ms(false, timing);
  for (int i = 0; i < kActionCount; ++i) {
    CW_CHECK(open_total >= open_delay_ms(i, timing) + timing.item_ms);
    CW_CHECK(close_total >= close_delay_ms(i, timing) + timing.close_ms);
  }
  CW_CHECK(open_total >= timing.disc_ms);
  CW_CHECK(close_total >= timing.close_disc_ms);
}

}  // namespace
