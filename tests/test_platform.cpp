#include <windows.h>

#include <string>

#include "platform/file_io.h"
#include "platform/process_cleanup.h"
#include "platform/win32/win_util.h"
#include "test_framework.h"

namespace {
using namespace cw::platform;

CW_TEST(platform_text_conversion_and_path_helpers) {
  const std::string utf8 = "课堂悬浮轮盘 ClassWheel";
  const std::wstring wide = widen(utf8);
  CW_CHECK(!wide.empty());
  CW_CHECK_EQ(narrow(wide), utf8);
  CW_CHECK_EQ(base_name(L"C:\\a\\b\\ClassWheel.exe"), std::wstring(L"ClassWheel.exe"));
  CW_CHECK_EQ(base_name(L"C:/a/b/x.txt"), std::wstring(L"x.txt"));
  CW_CHECK_EQ(to_lower_ascii(L"EXPLORER.EXE"), std::wstring(L"explorer.exe"));
  CW_CHECK_EQ(trim_ws(L"  abc \r\n"), std::wstring(L"abc"));
}

CW_TEST(platform_atomic_text_file_roundtrip) {
  wchar_t temp_dir[MAX_PATH]{};
  const DWORD length = GetTempPathW(MAX_PATH, temp_dir);
  CW_CHECK(length > 0 && length < MAX_PATH);
  const std::wstring path = std::wstring(temp_dir, length) + L"ClassWheel_test_" +
                            std::to_wstring(GetCurrentProcessId()) + L".txt";

  const std::string first = "编号,姓名,权重\r\n1,张三,1.5\r\n";
  CW_CHECK(!write_text_file_atomic(path, first).has_value());
  {
    const ReadTextResult read = read_text_file(path);
    CW_CHECK(read.ok());
    CW_CHECK_EQ(read.data, first);
  }

  const std::string second = "第二版内容 without BOM";
  CW_CHECK(!write_text_file_atomic(path, second).has_value());
  {
    const ReadTextResult read = read_text_file(path);
    CW_CHECK(read.ok());
    CW_CHECK_EQ(read.data, second);
  }

  const ReadTextResult missing = read_text_file(path + L".missing");
  CW_CHECK(!missing.ok());
  CW_CHECK(!missing.error.empty());

  CW_CHECK(DeleteFileW(path.c_str()) != FALSE);
}

CW_TEST(platform_protected_process_allowlist) {
  CW_CHECK(is_protected_process_name(L"explorer.exe"));
  CW_CHECK(is_protected_process_name(L"EXPLORER.EXE"));
  CW_CHECK(is_protected_process_name(L"dwm.exe"));
  CW_CHECK(is_protected_process_name(L"svchost.exe"));
  CW_CHECK(is_protected_process_name(L"applicationframehost.exe"));
  CW_CHECK(!is_protected_process_name(L"notepad.exe"));
  CW_CHECK(!is_protected_process_name(L"chrome.exe"));
  CW_CHECK(!is_protected_process_name(L""));
}

}  // namespace
