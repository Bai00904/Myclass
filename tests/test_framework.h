#pragma once

#include <exception>
#include <functional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace cw::test {

class Failure : public std::exception {
 public:
  explicit Failure(std::string message) : message_(std::move(message)) {}
  [[nodiscard]] const char* what() const noexcept override { return message_.c_str(); }

 private:
  std::string message_;
};

struct TestCase {
  std::string name;
  std::function<void()> body;
};

inline std::vector<TestCase>& registry() {
  static std::vector<TestCase> tests;
  return tests;
}

struct Registrar {
  Registrar(std::string name, std::function<void()> body) {
    registry().push_back(TestCase{std::move(name), std::move(body)});
  }
};

inline std::string display(const std::wstring& text) {
  std::string out;
  out.reserve(text.size());
  for (const wchar_t ch : text) {
    out.push_back(ch >= 32 && ch < 127 ? static_cast<char>(ch) : '?');
  }
  return out;
}

template <typename T>
std::string display(const T& value) {
  std::ostringstream out;
  out << value;
  return out.str();
}

template <typename A, typename B>
std::string describe(const char* a_expr, const A& a, const char* b_expr, const B& b) {
  std::ostringstream out;
  out << a_expr << " != " << b_expr << "  (" << display(a) << " vs " << display(b) << ")";
  return out.str();
}

}  // namespace cw::test

#define CW_TEST(name)                                                             \
  static void cw_test_##name();                                                   \
  static ::cw::test::Registrar cw_registrar_##name(#name, cw_test_##name);        \
  static void cw_test_##name()

#define CW_CHECK(...)                                                             \
  do {                                                                            \
    if (!(__VA_ARGS__)) {                                                         \
      throw ::cw::test::Failure(std::string("CHECK 失败: ") + #__VA_ARGS__ +      \
                                "  @ " + __FILE__ + ":" + std::to_string(__LINE__)); \
    }                                                                             \
  } while (false)

#define CW_CHECK_EQ(actual, expected)                                             \
  do {                                                                            \
    const auto& cw_actual_ = (actual);                                            \
    const auto& cw_expected_ = (expected);                                        \
    if (!(cw_actual_ == cw_expected_)) {                                          \
      throw ::cw::test::Failure(                                                  \
          std::string("CHECK_EQ 失败: ") +                                           \
          ::cw::test::describe(#actual, cw_actual_, #expected, cw_expected_) +    \
          "  @ " + __FILE__ + ":" + std::to_string(__LINE__));                    \
    }                                                                             \
  } while (false)
