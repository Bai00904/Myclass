# 测试与验证记录

环境：Windows 11 x64（中文），Visual Studio 18 / MSVC 19.52.37032（v145），Windows SDK 10.0.26100，CMake 4.3.1-msvc1；当前桌面为 125% DPI 缩放。

## 2026-12-27 启动时请求管理员权限（第四轮）

用户追加要求：“新增使该应用启动时自动请求管理员权限，并帮我分析需要上传至 github 的文件”。

### 变更

- src/app/app.manifest: requestedExecutionLevel 由 asInvoker 改为 requireAdministrator（uiAccess=false）。清单仍由 app.rc 内嵌（/MANIFEST:NO）。
- README / ARCHITECTURE / ADR-0002 更新权限说明；新增 docs/adr/0004-admin-privilege.md；新增 docs/GITHUB_UPLOAD.md 分析上传清单；README 的直接运行入口改为引导到 GitHub Releases（源码仓库不提交 dist/ClassWheel.exe；.gitignore 已忽略 dist/、.vs/、build/、日志/数据）。
- 说明：requireAdministrator 意味着每次启动（包括登录自启动）都会弹 UAC，拒绝则程序不启动；--self-test / --preview 开发模式同样需要管理员权限。

### 第四轮验证

| 项目 | 结果 |
| --- | --- |
| cmake --preset vs2026 + cmake --build --preset vs2026-release（/W4 /WX） | 通过，0 警告 |
| ctest --preset vs2026-release | 2/2 通过（core 16 + platform 3；纯控制台测试不受清单提权要求影响） |
| 内嵌清单检查 | 用 Windows SDK mt.exe 从构建出的 ClassWheel.exe 提取资源 1，确认 requestedExecutionLevel level="requireAdministrator" uiAccess="false" |
| 运行 --self-test / --preview | 当前工具 shell 为非提权进程（PowerShell 检查 ELEVATED=False）；直接启动 requireAdministrator 的 exe 会进入 UAC 确认而无法在本会话自动确认，因此未在改清单之后再次执行 --self-test / --preview。程序源码逻辑自上次 34 项 PASS 后未改动，上一轮结果对业务逻辑仍成立；请用户在交互式桌面点击 UAC“是”后确认启动与托盘等表现 |
| 开机自启动 UAC 行为 / 管理员权限下一键下课 | 未实际登录重启或执行终止；逻辑上管理员令牌可 OpenProcess/终止同用户提权应用，系统/服务账户/保护名单规则不变 |

## 2026-12-27 大小减半 + 设置内大小调节（第三轮）

用户确认批注问题已手动修复，并要求“将悬浮球和圆盘大小改为原先的 1/2”，随后追加“设置中加个大小调节功能”。

### 实现要点

- 几何重新以“完整尺寸”为基准（ball 31 / wheel 168 / orbit 112 / action 29 / center 26 逻辑像素）；新增纯函数 ui/theme.h：ball_radius(s)、wheel_radius(s)、orbit_radius(s)、action_radius(s)、center_radius(s)、label_offset(s)、label_font_px(s)、palette_y(s)、popup_y(s)。默认 config.wheel_scale = 0.5 → 即上一版尺寸的一半（15.5 / 84 / 56 / 14.5 / 13）；图标高度按比例缩放（基准 30/27/28/23/32/28），标签字号 clamp 到至少 9px（50% 时为 10.5px）；调色盘与抽号卡片保持可读的固定尺寸并动态定位。
- 新增 AppConfig.wheel_scale（0.4–1.0，默认 0.5）与 config.ini 的 wheel.scale 键；解析非法值/越界会 warning 并回退 0.5；核心单测新增默认值、往返、越界回退断言。
- 设置窗口“外观与调色盘”区域新增 Trackbar（msctls_trackbar32，范围 40–100，刻度 10，初始 50）和右侧百分比标签；WM_HSCROLL → on_scale_slider_changed：commit_config 写盘 → Application::apply_config_from_settings → wheel->invalidate()；失败时滑块回退。
- WheelWindow::invalidate() 通过 applied_scale_ 检测比例变化 → sync_scale_change() 使用新的 clamp_ball 安全区（按当前 s 计算左右/上/下边距，让完整轮盘+阴影+调色盘/弹卡都留在工作区）重新夹紧悬浮球并回调保存位置；命中测试/绘制/定位全部使用同一 s。
- 设置窗口高度 700 → 740 逻辑像素，既有控件下移 42 像素，新增滑块行；程序/README/架构文档同步更新。

### 第三轮执行的验证

| 项目 | 结果 |
| --- | --- |
| cmake --build --preset vs2026-release（/W4 /WX） | 通过，0 警告 |
| ctest --preset vs2026-release | 2/2 通过（core 16 + platform 3；含 wheel.scale 默认值/往返/越界回退新断言） |
| ClassWheel.exe --self-test（临时数据目录） | 退出码 0，**34 项 PASS / 0 FAIL**；新增 3 项：设置里有大小滑块、把滑块设为 60% 后 config.wheel_scale=0.6 且写盘、设回 50% 后恢复 0.5 且 config.ini 含 wheel.scale=0.5 |
| ClassWheel.exe --preview（默认 50%） | 7 张 PNG 重新生成；悬浮球（直径 31 逻辑像素）与圆盘（半径 84）目视确认为此前一半；设置截图出现“悬浮球与圆盘大小”滑块与 50% |
| 边界预览 | 临时数据目录写 wheel.scale=1.0 与 0.4 各渲染预览：100% 恢复上一版完整灰白布局（调色盘回到 y=134），40% 最小档无裁切、标签仍可读；未发现与调色盘/弹卡重叠 |
| 真实桌面滑块拖动复测 | CUA 授权仍不可用，未做真实鼠标拖动；滑块消息路径由 --self-test 直接发送 TBM_SETPOS + WM_HSCROLL 验证，请用户在真实桌面手动确认显示效果 |

## 2026-12-27 手动测试反馈后的修复（第二轮）

用户反馈“手动测试批注时无法进行批注；检查更新链接限定在 Bai00904/Myclass/releases 且只保留检查更新按钮；悬浮球及展开背景改成灰白色半透明风格”。

### 根因与修复

- **批注无法画线（真实鼠标路径）**：AnnotationOverlay 使用 WS_EX_LAYERED + UpdateLayeredWindow，其逐像素命中按 alpha 判定；没有笔迹的空白画布 alpha=0 时鼠标消息全部穿到下层窗口，真实点击永远到不了批注层（上一轮的 --self-test 是 SendMessage 直接发给 overlay，绕过了命中测试，所以未暴露）。修复：AnnotationOverlay::render 每帧 begin_frame 后调用 canvas_.fill_alpha(1)，整层以 1/255 的近乎不可见 alpha 覆盖虚拟桌面，从而能接收 WM_LBUTTONDOWN/WM_MOUSEMOVE/WM_LBUTTONUP；同时保持 NOACTIVATE，并由 Application 在显示批注层后立即把轮盘 SetWindowPos 回最上层，轮盘与调色盘点击不受影响。已检查绘制代码与窗口样式，修复后重新运行 --self-test（31 PASS）与 --preview。
- **更新来源固定 + 只保留按钮**：删除设置窗口的 URL EDIT 控件（及 EM_SETCUEBANNER）、相关读取/保存逻辑与 AppConfig.update_endpoint；新增 src/platform/update_source.h 常量：Releases 页面 https://github.com/Bai00904/Myclass/releases，API https://api.github.com/repos/Bai00904/Myclass/releases/latest。检查更新按钮只请求固定 API；发现新版本时只打开固定 Releases 页面，不使用 API 返回的 html_url；失败提示同样给出该固定地址。设置窗口改为一枚“检查更新”按钮 + 只读来源说明 + 版本号；旧配置的 update.endpoint 会被静默忽略。
- **灰白色半透明主题**：WheelWindow 的圆盘/悬浮球/按钮/图标/标签颜色与 alpha 全面替换（见 docs/ARCHITECTURE.md 的“灰白半透明主题”与 CHANGELOG[Unreleased]）；应用图标同步改为灰白；带字图标增加 text_override 以保证“下课 / 1 2”在深色形状上可读、“设置”在浅色齿轮孔内可读。通过 --preview 重新渲染 7 张 PNG 并逐张目视检查（新的 docs/screenshots 即为更新后的灰白主题）。

### 第二轮执行的验证

| 项目 | 结果 |
| --- | --- |
| cmake --preset vs2026 && cmake --build --preset vs2026-release（/W4 /WX） | 通过，0 警告 |
| ctest --preset vs2026-release | 2/2 通过（core 16 + platform 3；移除 update_endpoint 后配置相关用例同步调整仍通过） |
| ClassWheel.exe --self-test（临时数据目录） | 退出码 0，31 项 PASS |
| ClassWheel.exe --preview 新目录 | 退出码 0，7 张 PNG；目视确认灰白半透明风格、图标文字对比度、设置页只剩检查更新按钮与固定来源说明 |
| 真实桌面手动点击批注 | 当前会话的 CUA 授权仍超时，未进行真实鼠标操作复测；根因是分层窗口 alpha 命中，修复采用与已验证可点击的 DismissCatcher 相同的 alpha=1/255 手法；请用户在交互式桌面确认实际画线效果 |

注：--self-test 仍通过直接 SendMessage 驱动窗口过程，因此只能验证批注层的消息处理逻辑与文档变化，不能证明真实鼠标命中；本轮新增的 fill_alpha(1) 是针对命中测试根因的修复，真实命中仍需手动验证（这也是上一轮验证方法的盲区，特此说明）。

## 第一轮已执行的验证

| 项目 | 命令 / 方法 | 结果 |
| --- | --- | --- |
| Release 全量构建 | cmake --build … --config Release（/W4 /permissive- /WX /utf-8，四个 target 与全部测试） | 通过；无警告、无错误。ClassWheel.exe 约 750 KB，静态运行库 |
| 核心单测 | build/vs2026/Release/classwheel_tests.exe（也由 ctest 运行） | 16/16 通过 |
| 平台单测 | build/vs2026/Release/classwheel_platform_tests.exe | 3/3 通过（UTF-8/16 转换、原子文件往返、受保护进程映像名单） |
| CTest | ctest --preset vs2026-release | 2/2 测试套件通过 |
| 应用内自测 | ClassWheel.exe --self-test（临时 CLASSWHEEL_DATA_DIR） | 退出码 0；31 项 PASS，0 项 FAIL |
| 预览渲染 | ClassWheel.exe --preview <目录> | 退出码 0；生成 7 张 PNG（见 docs/screenshots/），逐张目视检查 |
| 正常启动 | timeout 6s ClassWheel.exe（CLASSWHEEL_DATA_DIR=.devdata） | 消息循环持续运行；创建 config.ini / roster.csv / 日志；无崩溃 |

### --self-test 覆盖的 31 项（第一轮；第三轮新增 3 项后共 34 项）

通过 SendMessage 向真实窗口过程发送鼠标消息（与真实输入走同一套命中测试、SetCapture、定时器、回调）：

1. 轮盘窗口、DismissCatcher、批注层窗口创建成功；
2. 单击悬浮球展开；展开后点击顶部按钮启动跳字（roll_active 为 true）；
3. 2.6 s 后完成加权不放回抽取：临时列表 2 → 1；结果停留直到点击；
4. DismissCatcher 在结果展示期间可见；向它发送鼠标按下会调用 dismiss，结果层关闭且不再抽一次；
5. 点击中心收起后临时列表由 1 重置为 2；
6. 再次展开并连续抽完 2 人：第二抽后临时列表为空并立即重置回 2 人（抽完时重置）；
7. 点击“批注”进入批注状态、批注层可见；
8. 调色盘点击：选第 5 个色块使 active_color=4，选第 3 档粗细使 active_width=2；
9. 向批注层发送按下/移动/抬起：生成 1 笔，笔画颜色等于所选调色盘颜色；
10. 点击“撤销”：笔迹清空且历史清空；
11. 再画一笔 → 点“清屏”：笔迹清空但可撤销；点“撤销”：整笔恢复；
12. 再点“批注”退出：批注层隐藏，但笔迹仍保留 1 笔；
13. 点“设置”打开设置窗口；用真实 WM_COMMAND(BN_CLICKED) 触发“添加”：名单 +1、临时列表按新人数的名单重置、roster.csv 中出现测试学生；
14. config.ini 中 pen.color=4、pen.width=2 已落盘；
15. 受保护映像名单：explorer.exe（大小写不敏感）、dwm.exe 受保护；notepad.exe 不在保护名单。

自测只在临时数据目录（CLASSWHEEL_DATA_DIR）运行，会向该目录的名单追加名为“自测学生”的 T999 记录。它**不会执行** TerminateProcess 相关流程。

### 预览检查发现并修复的问题（开发记录）

- 撤销 / 清屏图标最初显示为深色：对应 SVG 把 fill/fill-opacity 写在 <g> 上，解析器最初只读 <path> 自身属性；已实现 fill/stroke 等属性从 <g> 继承。
- 轮盘圆盘中央出现一条亮线：GDI+ 渐变矩形越过线性渐变终点导致；改为覆盖整个圆盘的渐变，消除伪影。
- 底部“清屏”标签贴到圆盘边缘：轮盘半径 158 → 168 逻辑像素，为标签预留空隙。
- 结果卡片高光时文字被白色扫光冲淡：把扫光层移到文字之下并降低强度，文字保持清晰。
- 设置窗口出现多余水平滚动条、权重占位文字被截断：缩小列宽总和（留出垂直滚动条宽度）并缩短占位文案。

## 未验证 / 环境限制（如实记录）

| 项目 | 原因 | 状态 |
| --- | --- | --- |
| 真实桌面上的 CUA 截图与鼠标点击 | 请求 Computer Use 访问本应用时审批超时（APP_ACCESS_TIMED_OUT），按规则不再重试；改用应用自身消息驱动自测与离屏预览 | 自测等价覆盖窗口消息路径；**未**在真实桌面上目视悬浮球叠加桌面效果 |
| 托盘图标与右键菜单 | 自动化 shell 会话里 Shell_NotifyIconW(NIM_ADD) 返回错误 5（拒绝访问）；日志有 warning，但程序继续运行 | 代码与回退日志已实现；需在交互式桌面手动验证 |
| 开机自启动的真实登录生效 | 同上，非交互式会话无法验证实际重启登录 | 注册表写入/删除逻辑已实现；单机验证可在设置中勾选后用 reg query HKCU\Software\Microsoft\Windows\CurrentVersion\Run 检查 |
| 一键下课真实终止 | 会结束用户正在使用的前台应用，属于破坏性操作，未自动执行 | 名单保护、确认开关、报告代码与保护名单检查已通过；真实 TerminateProcess 路径未端到端运行 |
| 检查更新网络请求 | 未在无人值守环境实际发起外网请求 | JSON 解析、版本比较有单测；WinHTTP 封装编译通过；更新源与按钮已固定为 Bai00904/Myclass 的 Releases（第二轮修改），未实际点击验证 |
| 多显示器 / 其他 DPI / 其他 Windows 版本 | 本机仅 125% 缩放单显示器环境 | 坐标/DPI 代码有处理，但未逐一实测 |
| VS 2022 与 CI workflow | 本机仅安装 VS 2026 | 仅本地用 VS 18 生成器验证；CI 配置按 windows-latest 常见工具链编写，未在 GitHub 上实际运行 |

## 复现方式

~~~powershell
# 请使用临时数据目录，避免测试学生写进自己的名单
$env:CLASSWHEEL_DATA_DIR = "$PWD\devdata-selftest"
.\dist\ClassWheel.exe --self-test
type devdata-selftest\logs\classwheel.log | Select-String "self-test"

$env:CLASSWHEEL_DATA_DIR = "$PWD\devdata-preview"
.\dist\ClassWheel.exe --preview "$PWD\preview-out"
~~~