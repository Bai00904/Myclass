#include "platform/process_cleanup.h"

#include <dwmapi.h>
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "platform/win32/unique_handle.h"
#include "platform/win32/win_util.h"

namespace cw::platform {
namespace {

// Windows 核心进程、外壳与输入体验组件：即便它们恰好有可见窗口，也不能被“下课”结束。
constexpr std::array<std::wstring_view, 42> kProtectedNames{
    L"system", L"system idle process", L"registry", L"memory compression", L"secure system",
    L"smss.exe", L"csrss.exe", L"wininit.exe", L"services.exe", L"lsass.exe", L"lsaiso.exe",
    L"winlogon.exe", L"svchost.exe", L"dwm.exe", L"fontdrvhost.exe", L"explorer.exe",
    L"spoolsv.exe", L"ctfmon.exe", L"sihost.exe", L"taskhostw.exe", L"runtimebroker.exe",
    L"searchhost.exe", L"searchapp.exe", L"searchui.exe", L"startmenuexperiencehost.exe",
    L"shellexperiencehost.exe", L"textinputhost.exe", L"applicationframehost.exe", L"widgets.exe",
    L"lockapp.exe", L"logonui.exe", L"smartscreen.exe", L"securityhealthservice.exe",
    L"securityhealthsystray.exe", L"msmpeng.exe", L"nissrv.exe", L"audiodg.exe", L"conhost.exe",
    L"dashost.exe", L"searchindexer.exe", L"taskhost.exe", L"spoolss.exe"};

struct EnumContext {
  DWORD own_pid = 0;
  DWORD own_session = 0;
  std::vector<DWORD> process_ids;
};

BOOL CALLBACK collect_foreground_window(HWND window, LPARAM lparam) {
  auto& context = *reinterpret_cast<EnumContext*>(lparam);

  if (IsWindowVisible(window) == FALSE) return TRUE;
  if (GetWindowTextLengthW(window) == 0) return TRUE;

  const LONG_PTR ex_style = GetWindowLongPtrW(window, GWL_EXSTYLE);
  if ((ex_style & WS_EX_TOOLWINDOW) != 0) return TRUE;
  if (GetWindow(window, GW_OWNER) != nullptr) return TRUE;

  // DWM 标为 cloaked 的窗口（例如挂起的 UWP 应用）用户看不到，不视为前台。
  BOOL cloaked = FALSE;
  if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) &&
      cloaked != FALSE) {
    return TRUE;
  }

  DWORD pid = 0;
  GetWindowThreadProcessId(window, &pid);
  if (pid == 0 || pid == context.own_pid) return TRUE;

  DWORD session = 0;
  if (!ProcessIdToSessionId(pid, &session) || session != context.own_session) return TRUE;

  if (std::find(context.process_ids.begin(), context.process_ids.end(), pid) ==
      context.process_ids.end()) {
    context.process_ids.push_back(pid);
  }
  return TRUE;
}

[[nodiscard]] bool runs_as_service_account(HANDLE process) {
  UniqueKernelHandle token;
  if (!OpenProcessToken(process, TOKEN_QUERY, token.put())) {
    return false;
  }
  DWORD needed = 0;
  GetTokenInformation(token.get(), TokenUser, nullptr, 0, &needed);
  if (needed == 0) {
    return false;
  }
  std::vector<std::byte> buffer(needed);
  if (!GetTokenInformation(token.get(), TokenUser, buffer.data(), needed, &needed)) {
    return false;
  }
  const auto* user = reinterpret_cast<const TOKEN_USER*>(buffer.data());
  for (const WELL_KNOWN_SID_TYPE type :
       {WinLocalSystemSid, WinLocalServiceSid, WinNetworkServiceSid}) {
    std::array<std::byte, SECURITY_MAX_SID_SIZE> sid{};
    DWORD sid_size = static_cast<DWORD>(sid.size());
    if (CreateWellKnownSid(type, nullptr, sid.data(), &sid_size) &&
        EqualSid(user->User.Sid, sid.data())) {
      return true;
    }
  }
  return false;
}

[[nodiscard]] std::wstring image_name_of(DWORD pid, HANDLE process) {
  std::vector<wchar_t> buffer(1024);
  DWORD length = static_cast<DWORD>(buffer.size());
  if (QueryFullProcessImageNameW(process, 0, buffer.data(), &length) && length > 0) {
    return base_name(std::wstring_view(buffer.data(), length));
  }
  return L"PID " + std::to_wstring(pid);
}

}  // namespace

bool is_protected_process_name(std::wstring_view image_name) {
  if (image_name.empty()) {
    return false;
  }
  const std::wstring lowered = to_lower_ascii(image_name);
  return std::ranges::any_of(kProtectedNames, [&](std::wstring_view name) {
    return name == lowered;
  });
}

CleanupReport terminate_foreground_apps() {
  CleanupReport report;
  EnumContext context;
  context.own_pid = GetCurrentProcessId();
  if (!ProcessIdToSessionId(context.own_pid, &context.own_session)) {
    context.own_session = 0;
  }
  EnumWindows(&collect_foreground_window, reinterpret_cast<LPARAM>(&context));

  const std::wstring own_image = to_lower_ascii(base_name(module_file_path()));

  for (const DWORD pid : context.process_ids) {
    UniqueKernelHandle process(OpenProcess(
        PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid));
    if (!process) {
      const DWORD error = GetLastError();
      if (error == ERROR_ACCESS_DENIED) {
        report.failed.push_back(L"PID " + std::to_wstring(pid) + L"（权限不足，未结束）");
      }
      // ERROR_INVALID_PARAMETER 等通常表示进程在枚举后已经自行退出，忽略即可。
      continue;
    }

    const std::wstring image = image_name_of(pid, process.get());
    if (is_protected_process_name(image) || runs_as_service_account(process.get()) ||
        to_lower_ascii(image) == own_image) {
      report.protected_skipped.push_back(image);
      continue;
    }

    // TerminateProcess 不会给应用保存的机会，所以设置窗口默认会在调用前二次确认。
    if (TerminateProcess(process.get(), 1) == FALSE) {
      report.failed.push_back(image + L"：" + last_error_text(GetLastError()));
      continue;
    }
    WaitForSingleObject(process.get(), 200);
    report.terminated.push_back(image);
  }
  return report;
}

}  // namespace cw::platform
