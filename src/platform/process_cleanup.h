#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace cw::platform {

struct CleanupReport {
  std::vector<std::wstring> terminated;
  std::vector<std::wstring> failed;
  std::vector<std::wstring> protected_skipped;
};

/// 结束除系统进程与自身进程以外的“前台应用进程”。
///
/// 判定口径：当前会话中拥有可见、未最小化到托盘/无 owner、非工具窗口的顶层窗口的进程。
/// 保护策略（详见 docs/ADR-0002-one-click-dismiss.md）：
///  - 跳过自身 PID 与同映像名的进程；
///  - 跳过服务账户（SYSTEM / LocalService / NetworkService）的进程；
///  - 跳过 Windows 核心进程与外壳（explorer、开始菜单、输入法等）的已知映像名。
[[nodiscard]] CleanupReport terminate_foreground_apps();

/// 供单元测试 / 审计检查：该映像名是否受保护。
[[nodiscard]] bool is_protected_process_name(std::wstring_view image_name);

}  // namespace cw::platform
