# Changelog

本项目遵循语义化版本（MAJOR.MINOR.PATCH）；格式参考 Keep a Changelog。

## [Unreleased] - 2026-12-27

### Fixed

- **批注模式手动操作无法画线**：全屏 AnnotationOverlay 的空白区域 alpha 原本为 0，分层窗口的鼠标命中测试会把点击全部穿透，导致根本收不到 WM_LBUTTONDOWN（自动自测直接向窗口发消息，因此此前没有发现）。现在批注层每帧把整层 alpha 设为 1/255：肉眼近乎不可见，但整块虚拟桌面都能接收按下/拖动，同时保持 NOACTIVATE 与“轮盘在批注层之上”的 Z 序。

### Changed

- **灰白色半透明主题**：悬浮球与展开圆盘背景由高饱和蓝色改为低饱和灰白玻璃（上浅下深的灰白渐变，圆盘 alpha 约 0.73–0.81、悬浮球约 0.70–0.80），降低阴影强度；图标/按钮改为深灰图形与半透明白色圆钮，标签改为深灰字 + 浅色投影；带字图标的文字做对比度覆盖（下课/1 2 用浅字、设置齿轮圆孔内用深字）；托盘/窗口图标同步改为灰白风格。设置窗口标题带保留蓝色作为品牌色。
- **检查更新固定来源**：移除设置里的更新地址输入框与 AppConfig.update_endpoint 配置（旧配置键静默忽略），只保留“检查更新”按钮；检查与打开下载页都限定为 https://github.com/Bai00904/Myclass/releases（API 入口为 https://api.github.com/repos/Bai00904/Myclass/releases/latest），不再使用 Release JSON 返回的任意 html_url。界面显示固定更新来源说明与当前版本号。
- **启动时请求管理员权限**：app.manifest 的 requestedExecutionLevel 由 asInvoker 改为 requireAdministrator（uiAccess=false），每次启动（含 --self-test/--preview 与登录自启动）都会由 UAC 请求提权，拒绝则不启动；“一键下课”因此可结束普通用户及被 UAC 提权的前台应用（受保护账户/映像/其它会话仍跳过）。代价与回退方式见 docs/adr/0004-admin-privilege.md 与 README 已知限制。
- **默认大小改为完整尺寸的一半**：轮盘几何以完整尺寸（球半径 31、圆盘 168、轨道 112、按钮 29、中心 26 逻辑像素）为基准，默认 wheel_scale=0.5 → 球 15.5、圆盘 84、轨道 56、按钮 14.5、中心 13；图标高度随比例缩放；标签字号下限 9px（50% 时 10.5px）保证可读；调色盘与抽号卡片保持原可读尺寸，并随轮盘大小动态定位到其上方。
- **设置内大小调节**：新增 AppConfig.wheel_scale（0.4–1.0，默认 0.5）与 config.ini 的 wheel.scale 键；设置“外观与调色盘”区域新增 40%–100% Trackbar 与实时百分比显示，WM_HSCROLL 即时写入配置并重绘；放大后自动把悬浮球夹到能让完整轮盘/调色盘/弹卡留在工作区的位置并保存；命中测试、绘制、定位统一使用同一比例；单测覆盖默认值/往返/非法比例回退。
- 文档与截图同步更新；--self-test 扩展为 34 项全过（新增大小滑块 3 项），核心 16 + 平台 3 个单测全过；--preview 在默认 50% 重新生成 7 张截图，并额外检查 40% 与 100% 预览无裁切/重叠。

## [1.0.0] - 2026-12-27

### Added

- 半透明悬浮球与六功能径向轮盘（Win32 分层窗口 + GDI+ 自绘）：可拖动/记忆位置；展开按顶部起顺时针、收起按逆时针；easeOutBack / easeInBack 非线性动画。
- 抽取学号：CSV 名单（编号/姓名/权重）加权、不放回抽取；<random> 的 mt19937 + discrete_distribution；先快后慢跳字动画；0.6 秒高光；点击任意位置关闭；临时列表在收起及抽完时重置。
- 屏幕批注：六色调色盘 + 三档粗细；离开轮盘后在屏幕顶层画线；退出隐藏但保留记录；可撤销/清屏；清屏可撤销；历史最多 64 步。
- 一键下课：确认对话框、前台可见窗口进程判定、服务账户与系统/外壳映像保护、结果汇总；确认开关可在设置中关闭。
- 设置窗口（单页三段布局）：名单增删改与即时校验、调色盘 ChooseColor 修改/恢复默认、开机自启动（HKCU Run）、更新地址与检查更新（WinHTTP，后台线程）。
- 托盘图标与右键菜单；关闭/最小化设置窗口隐藏到托盘；Explorer 重启后重新注册托盘图标；第二实例唤起设置。
- PerMonitorV2 DPI 适配；便携数据目录环境变量 CLASSWHEEL_DATA_DIR；结构化日志与轮转。
- CMake（core/platform/ui/exe 四 target）、MSVC /W4 /WX、静态运行库、图标与示例名单的 CMake 内嵌；GitHub Actions CI；MIT LICENSE、README、架构文档、3 篇 ADR、CHANGELOG、.clang-format/.clang-tidy。
- 测试：16 个核心单测（CSV/抽取/批注历史/配置/版本/缓动/时序）+ 3 个平台单测 + 31 项应用内 --self-test（真实窗口消息驱动）；--preview 离屏 PNG 视觉回归（7 张）。

### Changed

- 移除旧的 Myclass 单文件示例工程（原 Myclass.cpp 仅输出 10 个 1–55 随机数）及其 Visual Studio 解决方案、x64 中间产物与 .vs 缓存；由根目录 CMake C++23 工程替代。
- 将 task/ 中的功能 SVG 图标移动到 assets/icons/ 并重命名（ball/draw/annotate/undo/clear/settings/leave/back/menu）；参考图副本保存在 assets/reference/。
- SVG 图标以原始矢量路径渲染（支持 <g> 属性继承与 <text>）并在按钮悬停/禁用状态下调整整体透明度。

### Known limitations

- 未在真实交互式桌面上完成托盘图标、开机自启动登录、真实 TerminateProcess 与联网更新检查的端到端验证（环境/破坏性限制，详见 docs/VERIFICATION.md）。
- 批注仅保存在内存中；无重做、导出/保存图片、触控笔压感；UWP 与高权限应用不会/不能被结束。
- 仅 Windows 10 1809+ / 11 x64；需要 VS 2026 工具集或 VS 2022 17.10+（C++23 std::expected）。

[1.0.0]: https://github.com/Bai00904/Myclass/releases/tag/v1.0.0
