# ADR-0002：一键下课的安全边界

- 状态：已采纳（2026-12-27）
- 范围：一键下课行为

## 背景

task/goal.txt 要求“一键下课：结束除系统进程和自身进程以外的前台进程”。这是一项不可撤销、可能丢失用户未保存工作的破坏性操作；而“系统进程”没有唯一权威定义；不同会话、权限与 UWP 宿主模型也使简单的“按窗口枚举后全杀”很危险（例如把 Explorer 或 DWM 杀掉会导致桌面不可用）。

## 决定

1. **始终保护自身**：跳过本进程 PID 以及同名映像的另一副本。
2. **只针对当前会话里有可见顶层窗口的进程**：IsWindowVisible、非空标题、非 WS_EX_TOOLWINDOW、无 owner、不被 DWMWA_CLOAKED 标记；通过 ProcessIdToSessionId 过滤当前会话（避免触及其他会话/服务）。
3. **服务账户保护**：OpenProcessToken + TokenUser，跳过 LocalSystem / LocalService / NetworkService SID。
4. **核心与外壳映像名保护白名单**（大小写不敏感）：system、registry、smss、csrss、wininit、services、lsass、lsaiso、winlogon、svchost、dwm、fontdrvhost、explorer、spoolsv、ctfmon、sihost、taskhostw、runtimebroker、SearchHost/SearchApp/SearchUI、StartMenuExperienceHost、ShellExperienceHost、TextInputHost、ApplicationFrameHost、widgets、lockapp、logonui、smartscreen、SecurityHealthService、MsMpEng、audiodg、conhost、dashost、searchindexer 等 42 个名称（见 process_cleanup.cpp）。Explorer 与输入法宿主也在其中：结束它们会破坏桌面可用性，因此归入“系统”保护范围。
5. **先确认、再执行**：默认 confirm.end_class=true，由 Application 弹出 MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2|MB_TOPMOST 的警告；可在设置关闭确认。确认文本明确提示未保存内容可能丢失。
6. **为每次动作用 TerminateProcess，不尝试“优雅关闭”**：避免被保存对话框/无响应窗口卡住；对已退出/句柄失效的 PID 忽略；权限不足（受保护的高权限进程）列入 failed 并在结果中说明。
7. **结果可解释**：结束后以 MessageBox 汇总已结束、未能结束的映像名，以及“系统/外壳/自身已自动排除”的说明；同时写入结构化日志（end-class started/finished/terminated）。

## 后果

- 正面：不会误杀桌面、输入法、系统服务与自身；行为可预测且结果透明；把危险的“关闭其它应用”操作限制在用户显式确认之后。
- 负面/限制：UWP 应用通常由 ApplicationFrameHost 承载，按当前规则会被保护而无法结束；某些拥有可见窗口但不在前台（被其他窗口遮挡）的应用同样会被结束（“前台”按“有可见顶层窗口”解释）；可能结束正在运行且未保存工作的程序——因此默认确认不可省略。
- 后续：若需要“仅结束真正 Alt-Tab 可切换的 UWP/最小化窗口”或“优雅关闭优先”等策略，应新增明确设置与单测，而不是放宽保护名单。
- 2026-12-27 更新：应用清单改为 requireAdministrator（见 ADR-0004），ClassWheel 始终以管理员权限运行；因此普通用户上下文及被 UAC 提权的前台应用通常都可结束，而 SYSTEM/服务账户、其它会话/不同账户与被保护的系统/外壳进程仍会跳过或因权限不足列入失败清单。
