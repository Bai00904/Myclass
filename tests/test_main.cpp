#include <exception>
#include <iostream>

#include "test_framework.h"

int main() {
  int failed = 0;
  int passed = 0;
  for (const auto& test : cw::test::registry()) {
    try {
      test.body();
      ++passed;
      std::cout << "[PASS] " << test.name << "\n";
    } catch (const std::exception& error) {
      ++failed;
      std::cout << "[FAIL] " << test.name << " : " << error.what() << "\n";
    }
  }
  std::cout << "\n" << passed << " passed, " << failed << " failed\n";
  return failed == 0 ? 0 : 1;
}
