# ClassWheel · 课堂悬浮轮盘

一个面向 Windows 课堂场景的开源 C++ 桌面应用：平时是灰白色半透明玻璃悬浮球，点击后以非线性的回弹动画顺时针展开六功能径向轮盘（低饱和灰白半透明，尽量不遮挡背后的课堂内容）；点击中心再以逆时针动画收回悬浮球。无第三方运行库依赖，界面用 Win32 分层窗口 + GDI+ 自绘，全部资源内嵌在单个可执行文件中。

![展开后的悬浮轮盘](docs/screenshots/wheel-expanded.png)

## 功能

- **悬浮球 / 径向轮盘**：灰白色半透明磨砂玻璃风格（降低不透明度、上浅下深灰白渐变、深灰图标与文字），置顶、不抢焦点；可拖动并记住位置。**默认大小为完整尺寸的 50%，可在设置中用滑块在 40%–100% 之间调整（即时生效并保存）。**从顶部开始顺时针依次展开 **抽取学号、批注、撤销、清屏、设置、一键下课**；收起时按逆时针顺序飞回中心。展开使用 easeOutBack，收起使用 easeInBack，圆盘与按钮分别缓动。
- **抽取学号**：读取名单（编号、姓名、权重），用 **std::mt19937 + std::discrete_distribution** 按权重不放回抽取；抽取前在按钮正上方显示先快后慢的跳字动画（约 2.6 秒），抽中结果为 0.6 秒扫光高光并 **点击任意位置关闭**。临时列表在收起回悬浮球或抽完时重置。
- **批注**：轮盘正上方弹出六色调色盘（三列两行）与三档粗细。进入批注状态后，在轮盘之外按住左键拖动即可在屏幕最上层画线；再次点击批注退出并隐藏笔迹，但记录保留，下次进入仍可见。调色盘颜色与选中项写入配置。
- **撤销**：恢复上一笔批注或被清屏清掉的整批笔迹（最多 64 步历史）。
- **清屏**：清空全部批注；清屏本身也可以被撤销。
- **一键下课**：二次确认后结束当前会话内拥有可见窗口的前台应用进程；系统关键进程、Windows 外壳（Explorer/开始菜单/输入法等）、服务账户进程以及 ClassWheel 自身会被保护（详见下文与 ADR）。
- **设置窗口**：平时隐藏到托盘；点击关闭或最小化都只是隐藏。可编辑抽取名单、修改六色调色盘、开启/关闭开机自启动与下课确认；更新来源固定，只保留 **检查更新** 按钮。

| 批注调色盘 | 抽号跳字 |
| --- | --- |
| ![批注调色盘](docs/screenshots/wheel-palette.png) | ![抽号跳字](docs/screenshots/wheel-rolling.png) |

| 抽中结果 + 0.6s 高光 | 设置窗口 |
| --- | --- |
| ![抽中结果](docs/screenshots/wheel-result.png) | ![设置窗口](docs/screenshots/settings.png) |

> 截图由程序自带的 **--preview** 模式直接渲染分层窗口的离屏画布并导出 PNG（见“测试与开发”），不依赖屏幕截图权限。当前预览环境为 125% DPI，所以图像是 750×875 的渲染尺寸。

## 直接运行

- 系统：Windows 10 1809+ / Windows 11，x64。需要交互式桌面会话（悬浮球、屏幕批注与托盘图标都是桌面 UI）。
- 可执行文件：本次交付副本为 [dist/ClassWheel.exe](dist/ClassWheel.exe)（本地，静态链接 MSVC 运行库，无需另装 VC Redist）。**源码仓库不提交 exe**：发布后请从 [GitHub Releases](https://github.com/Bai00904/Myclass/releases) 页面下载，或使用 CI 的 ClassWheel-win-x64 artifact / 按下文从源码构建。
- **启动权限**：应用清单要求管理员权限（requireAdministrator）。启动时 Windows 会弹出 UAC 确认框（未签名时发布者显示为“未知发布者”）；**必须点击“是”才能运行**，拒绝则程序不会启动。登录自启动时同样会弹 UAC。
- 首次启动会在 **%APPDATA%\ClassWheel** 生成：
  - **config.ini**：调色盘颜色、笔迹粗细、当前选中项、悬浮球位置、下课确认开关、悬浮球/圆盘大小（wheel.scale）；
  - **roster.csv**：30 人的示例名单（可直接在设置中改，也可用 Excel/文本编辑器改）。
- 日志位于 **%LOCALAPPDATA%\ClassWheel\logs\classwheel.log**（>2 MB 自动轮转一次）。

### 便携模式 / 测试隔离

设置环境变量 **CLASSWHEEL_DATA_DIR** 后，配置、名单与 logs 子目录都放到该目录，不写 %APPDATA% / %LOCALAPPDATA%。适合 U 盘或自动化测试：

~~~powershell
$env:CLASSWHEEL_DATA_DIR = "D:\ClassWheelPortable"
.\build\vs2026\Release\ClassWheel.exe   # 或 GitHub Releases 下载的 ClassWheel.exe
~~~

## 操作说明

| 操作 | 行为 |
| --- | --- |
| 收起状态单击悬浮球 | 顺时针展开轮盘（650 ms 左右） |
| 收起状态按住拖动悬浮球 | 移动悬浮球位置，松手即保存到 config.ini |
| 点击轮盘中心按钮 | 逆时针收起回悬浮球；同时退出批注状态并重置抽取临时列表 |
| 顶部“抽取学号” | 开始抽取动画；结果展示后点击屏幕任意位置关闭 |
| 右上“批注” | 进入/退出批注状态；进入后显示调色盘，隐藏时保留记录 |
| 右下“撤销” / 底部“清屏” | 无可撤销内容 / 没有笔迹时按钮置灰，不响应点击 |
| 左下“设置” | 打开设置窗口（会先退出批注状态、关掉正在展示的结果层） |
| 左上“一键下课” | 默认弹出确认框；确认后结束其他前台应用进程并汇总结果 |
| 托盘图标 | 左键单击 / 双击打开设置；右键菜单可打开设置或退出 |

### 抽取规则

- 名单来自 **%APPDATA%\ClassWheel\roster.csv**；设置中的增/删/改会立即校验并原子写盘，同时刷新抽取临时列表。
- **权重越大越容易被抽中**；权重必须是有限正数（例如 1、1.5、2）。
- 一轮抽取内的“临时列表”是完整名单的副本；抽中的人会从临时列表移除，所以一轮内不会重复抽中同一人。
- **临时列表在收起回悬浮球时重置；抽完最后一人时也立即重置。**
- 动画里跳动的候选名字只是视觉反馈（在剩余学生中均匀变化）；最终结果才按权重抽样，由 <random> 的离散分布决定。
- 权重全为 0 或名单为空时不会抽人：名单为空会提示并打开设置；核心抽取函数对非法权重采取“视为 0、不选中”的保守策略。

### 批注规则

- 批注层覆盖整个虚拟桌面，始终位于普通窗口之上；悬浮轮盘和调色盘又在批注层之上，所以在轮盘/调色盘区域内按下不会误画线。
- 在轮盘外按下左键拖动画线，松开形成一笔并进入撤销历史；按下后被其他窗口抢走捕获的“半截线”会被丢弃，不写进文档。
- 批注层可见时整层不透明度最低为 1/255：看似全透明，但不会让鼠标点击穿透（分层窗口按 alpha 命中；alpha=0 的透明层收不到鼠标消息，这正是先前手动测试无法批注的原因，已修复）。
- 再次点击“批注”或收起轮盘、打开设置，都会隐藏批注层但保留图形记录；下次进入批注状态会重新显示。
- 撤销按操作顺序回退：上一笔批注、上一次清屏（恢复整批笔迹）依次可撤销，最多保留 64 份历史快照。

### 一键下课的安全边界

**这会强制结束进程，未保存的文档/聊天/浏览器内容可能丢失。** 默认会先弹出确认框（可在设置中关闭确认）。应用以管理员权限启动（见下文 UAC 说明），因此普通用户创建的前台应用以及被 UAC 提权的前台应用通常都能结束。

判定与保护逻辑：

1. 仅枚举**当前会话**中可见、有标题、非工具窗口、非 owned、未被 DWM cloak 的顶层窗口，收集 PID；
2. 跳过 ClassWheel 自身 PID 与同名映像；
3. 跳过以 SYSTEM / LocalService / NetworkService 令牌运行的进程；
4. 跳过 Windows 核心与外壳进程的已知映像名：explorer、dwm、csrss、winlogon、services、lsass、svchost、SearchHost、StartMenuExperienceHost、ApplicationFrameHost、TextInputHost、conhost 等（完整列表见 [src/platform/process_cleanup.cpp](src/platform/process_cleanup.cpp)）；
5. 其余进程使用 TerminateProcess 结束。ClassWheel 以管理员权限运行，因此同一用户创建的普通应用以及以管理员身份运行的前台应用通常都能结束；仍可能因其它权限上下文、受保护账户或系统策略而失败，失败项会列入“未能结束”并在结果里说明。

因此，Explorer 桌面、任务栏、文件对话框宿主等不会被结束；“开始菜单里能看到的 UWP 应用”（通常由 ApplicationFrameHost 承载）仍可能结束失败——这些都由上面的保护策略决定，而不是遗漏。该策略与取舍见 [ADR-0002](docs/adr/0002-one-click-dismiss-safety.md) 与 [ADR-0004（管理员权限）](docs/adr/0004-admin-privilege.md)。

### 设置窗口

- 名单：ListView 列出编号/姓名/权重；下方输入框 + **添加**、**应用到所选**（修改选中行）、**删除所选**。任何改动先经核心 Roster 校验（空字段、重复编号、非法权重会一次性列出），再原子保存 CSV 并刷新抽取会话。
- **打开数据文件夹**：用资源管理器打开配置/名单所在目录。
- **外观与调色盘**：
  - **悬浮球与圆盘大小**：滑块 40%–100%，右侧实时显示百分比；100% = 最初完整尺寸，默认 **50%**（即上一轮减半后的大小）。拖动即写入 config.ini 的 wheel.scale 并重绘轮盘；调色盘/抽号卡片保持可读尺寸并自动贴到新轮盘上方，同时自动约束悬浮球位置，避免放大后超出屏幕。
  - 批注调色盘：6 个色块按钮，点击弹出系统颜色选择对话框（ChooseColor）；**恢复默认颜色** 可还原为黑、白、红、黄、绿、蓝。
- 启动与更新：开机自启动（当前用户注册表 HKCU\Software\Microsoft\Windows\CurrentVersion\Run 的 ClassWheel 值）、下课确认开关、固定的更新来源说明与 **检查更新** 按钮（没有 URL 输入框，也没有其他更新设置）。
- **关闭**（X）或 **最小化** 都只隐藏到托盘；真正退出请用托盘菜单的“退出 ClassWheel”。

### 检查更新

- 更新来源固定为 **[https://github.com/Bai00904/Myclass/releases](https://github.com/Bai00904/Myclass/releases)**；设置中只有 **检查更新** 一个按钮（没有可编辑地址，也不能填写其他链接）。
- 点击按钮后，后台线程通过 WinHTTP（带超时、最多 1 MB 响应）请求固定地址 **https://api.github.com/repos/Bai00904/Myclass/releases/latest**，读取 tag_name，与本程序版本 **v1.0.0** 做语义化数字版本比较。
- 有新版本时显示更新信息并询问是否打开上述固定的 Releases 页面（不会使用服务端返回的其它链接）；不会自动下载安装，也不会静默更新。未认证的 GitHub API 有频率限制（HTTP 403 时会提示）。
- 发布新版本只需在 Bai00904/Myclass 仓库打 tag 并创建 Release，无需修改代码；如果将来迁移仓库，请修改 src/platform/update_source.h 后重新构建。

## 名单与配置格式

### roster.csv

UTF-8 CSV（可带 BOM），列顺序为 **编号,姓名,权重**；第一行表头（id,name,weight 或 编号,姓名,权重）可有可无，以 # 开头的行是注释，空行忽略，支持双引号包裹含逗号/换行的字段和 "" 转义。示例见 [assets/roster.example.csv](assets/roster.example.csv)。保存时会带 UTF-8 BOM，方便 Windows 版 Excel 识别中文。

### config.ini

UTF-8 的 key=value 文本，可手工编辑，损坏或非法的单项会回退默认值并在日志里记录 warning。主要键：

| 键 | 说明 |
| --- | --- |
| palette.0 … palette.5 | 六个色块的 #RRGGBB（顺序：黑、白、红、黄、绿、蓝） |
| pen.width.0 … pen.width.2 | 三档笔迹粗细（96 DPI 逻辑像素，0.5–32） |
| pen.color / pen.width | 当前选中的颜色索引 / 粗细索引（0 起） |
| ball.x / ball.y | 悬浮球中心的物理像素屏幕坐标（需成对出现；可省略） |
| confirm.end_class | 执行“一键下课”前是否确认（true/false） |
| wheel.scale | 悬浮球与圆盘大小比例（0.4–1.0；1.0 = 完整尺寸，0.5 = 默认的一半大小） |

旧版本配置中的 update.endpoint 键会被静默忽略：更新来源已固定为 Bai00904/Myclass 的 Releases，不再可配置。

## 从源码构建

要求：

- Windows 10/11 x64，安装 **Visual Studio 2026（v145 工具集）** 或 **Visual Studio 2022 17.10+** 的“使用 C++ 的桌面开发”工作负载（代码使用 C++23 的 **std::expected**）；Windows 10 SDK（本项目验证环境为 10.0.26100）。
- **CMake ≥ 3.28**（Visual Studio 自带 cmake 即可）。
- 不依赖任何第三方库；GDI+ / WinHTTP / Common Controls / Common Dialogs 都来自 Windows SDK。

Visual Studio 2026 生成器（本机验证）：

~~~powershell
cmake --preset vs2026
cmake --build --preset vs2026-release
ctest --preset vs2026-release
.\build\vs2026\Release\ClassWheel.exe
~~~

等价的手动命令：

~~~powershell
cmake -S . -B build -G "Visual Studio 18 2026" -A x64 -DBUILD_TESTING=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
~~~

Visual Studio 2022 17.10+ 用户可在 [CMakePresets.json](CMakePresets.json) 里使用 vs2022 预设（对应生成器 “Visual Studio 17 2022”）。也可以直接用 Ninja 生成器（需在 vcvars 环境中运行）：

~~~powershell
cmake -S . -B build-ninja -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build-ninja
ctest --test-dir build-ninja --output-on-failure
~~~

构建产物：build 目录下的 Release\ClassWheel.exe。根目录的 dist/ClassWheel.exe 是本次交付附带的一份 Release 构建（不要求提交到 Git）。

### 编译选项与工程结构

- CMake 4 个 target：**classwheel_core**（纯 C++ 核心逻辑，无 Win32 依赖）、**classwheel_platform**（Win32 / 文件 / 注册表 / 进程 / WinHTTP 封装）、**classwheel_ui**（分层窗口与 GDI+ 界面）、**ClassWheel**（WIN32 可执行文件）。
- MSVC /W4 /permissive- /WX（把警告视为错误，可用 CLASSWHEEL_WARNINGS_AS_ERRORS=OFF 关闭）/utf-8 /Zc:__cplusplus；静态链接 MSVC 运行库。
- 图标嵌入：CMake 配置阶段读取 assets/icons/*.svg 与示例名单，用 configure_file 生成 build 目录的 cw_assets.h；SVG 以原始字符串内嵌，运行时不依赖 assets 目录。改图标后重新运行 CMake 配置即可。
- 应用清单内嵌 Common Controls v6、PerMonitorV2 DPI 感知、**requireAdministrator（启动时通过 UAC 请求管理员权限）**、长路径支持与 Windows 10/11 兼容标记（见 src/app/app.manifest 与 app.rc）。

### 进一步阅读

- [架构与状态机](docs/ARCHITECTURE.md)
- [测试与验证记录](docs/VERIFICATION.md)
- ADR：[分层窗口 + GDI+ 自绘](docs/adr/0001-layered-window-gdiplus.md)、[一键下课安全边界](docs/adr/0002-one-click-dismiss-safety.md)、[数据与资源策略](docs/adr/0003-data-and-assets.md)、[管理员权限](docs/adr/0004-admin-privilege.md)
- [GitHub 上传文件清单与发布说明](docs/GITHUB_UPLOAD.md)
- [CHANGELOG](CHANGELOG.md)

## 测试与开发选项

~~~powershell
# 1) 单元测试：16 个核心逻辑用例 + 3 个平台用例，通过 CTest 运行
ctest --test-dir build -C Release --output-on-failure

# 2) 应用内自测：通过真实窗口消息驱动展开、抽号、点击关闭层、收起重置、
#    批注画线、调色盘选择、撤销/清屏/撤销清屏、设置窗口添加学生、大小滑块 50→60→50%
#    并检查文件落盘。
#    不会执行“一键下课”的终止逻辑，只检查受保护进程名单。
$env:CLASSWHEEL_DATA_DIR = "$PWD\devdata"
.\build\vs2026\Release\ClassWheel.exe --self-test
echo $LASTEXITCODE    # 0 = 全部通过；34 项检查记录在 devdata\logs\classwheel.log

# 3) 预览渲染：把悬浮球、展开轮盘、调色盘、跳字、结果高光、设置窗口、
#    批注层示例笔迹导出 PNG（保存到指定目录；本 README 的截图即来自这里）。
.\build\vs2026\Release\ClassWheel.exe --preview "$PWD\preview-out"
~~~

**--self-test** 与 **--preview** 是内置开发/视觉回归工具：不需要系统屏幕截图权限；--preview 不修改正式配置（请配合 CLASSWHEEL_DATA_DIR 使用）。--self-test 会把测试学生 T999 写进当前数据目录的名单，只应在临时数据目录运行。

核心单测覆盖：CSV 解析/序列化与错误行号、名单校验、加权与无放回抽取、随机种子可复现、抽完与重置语义、批注文档与清屏撤销快照、历史上限、配置容忍解析与往返、版本号与 Release JSON 解析、缓动函数与顺/逆时针时序表；平台测试覆盖 UTF-8/UTF-16 转换、原子文本写入读回与受保护进程名单。

CI 配置见 [.github/workflows/ci.yml](.github/workflows/ci.yml)（Windows + VS 2022 生成器：构建 + CTest）。

## 图标与素材

参考图与图标来自 task/ 原始需求；SVG 已移动到 **assets/icons/** 并在项目中（重命名以便 CMake 与跨平台文件名处理）；参考图副本在 **assets/reference/**。原始 goal.txt 与《高品质C++应用的特征.md》保留在 task/ 作为需求档案。

| 原文件 | 项目内文件 | 用途 |
| --- | --- | --- |
| p1.svg | assets/icons/ball.svg | 悬浮球笑脸、应用图标（运行时现场渲染 HICON） |
| 抽取学号.svg | assets/icons/draw.svg | 顶部抽取学号按钮 |
| 批注.svg | assets/icons/annotate.svg | 右上批注按钮 |
| 撤销.svg | assets/icons/undo.svg | 右下撤销按钮 |
| 清屏.svg | assets/icons/clear.svg | 底部清屏按钮 |
| 设置.svg | assets/icons/settings.svg | 左下设置按钮 |
| 一键下课.svg | assets/icons/leave.svg | 左上“下课”按钮 |
| 中央返回按钮.svg | assets/icons/back.svg | 轮盘中央的收起按钮（灰白主题下用深灰描边覆盖，使箭头在白圆上可见） |
| 功能菜单举例.svg | assets/icons/menu.svg | 设计参考（保留，未进入运行时 UI） |
| 参考.jpg / p1.png | assets/reference/ | 布局与轮廓参考 |

SVG 由自带的极简解析器（[src/ui/svg_icon.cpp](src/ui/svg_icon.cpp)）支持 M/L/H/V/C/S/Q/T/Z 路径、<g> 变换与 fill/stroke 继承、文本节；不是通用 SVG 引擎。灰白主题下运行时把图标覆盖为深灰 / 浅色（深色形状上的“下课”“1 2”“设置”文字用浅色，齿轮圆孔里的“设置”文字用深色），并按按钮状态放大透明度（普通 1.95×、悬停 2.15×、禁用 0.85×）。

## 已知限制与说明

- 只在当前机器的 Windows 11 x64 构建环境中验证；其他 Windows 版本/多显示器组合/缩放比例未逐一验证。默认 50% 与 40%/100% 边界已通过 --preview 离屏渲染检查，真实桌面滑块拖动请手动确认。录制环境无法完成 CUA 应用授权，因此桌面实际拖拽/托盘点击未做自动化 UI 验证；渲染、消息路径和业务行为由 --preview 与 --self-test 验证（详见 docs/VERIFICATION.md）。
- **托盘图标**通过 Shell_NotifyIconW(NIM_ADD) 注册；在本次自动化沙箱会话中返回“拒绝访问”（非交互式窗口站限制），在真实交互式桌面会话启动时应正常显示。托盘的打开设置/退出菜单代码与任务栏重启后的重新注册已实现但未在此环境实测。
- **开机自启动**写 HKCU Run，仅当前用户；由于程序清单要求管理员权限，登录自启动时同样会弹出 UAC 确认（拒绝则不会启动）。由于环境限制未在真实登录时端到端验证。关闭时只删除本程序的 ClassWheel 值。
- **管理员权限（UAC）**：清单 requireAdministrator 意味着每次启动都会弹 UAC；无管理员账户或点击“否”时程序不运行。`--self-test` / `--preview` 开发模式同样需要管理员权限。如不需要该权限，可将 src/app/app.manifest 的 requestedExecutionLevel 改回 asInvoker 后重新构建：此时“一键下课”无法结束比自身权限高的前台进程，其余功能不受影响。
- **一键下课**未在本机实际执行（避免结束用户正在使用的应用）；已验证受保护名单、确认开关和失败/跳过汇总代码，核心终止逻辑按“可见顶层窗口进程 + 服务账户保护 + 进程映像保护”实现。
- **检查更新**的网络拉取未在此环境实际点击验证；JSON 解析/版本比较有单测，WinHTTP 客户端带超时、证书校验（由 WinHTTP 默认）与 1MB 响应上限。
- 屏幕批注不是多用户白板；笔迹保存在内存中，应用重启后清空（任务要求“隐藏但留有记录”在本次会话内成立）。暂不支持触控笔压感、保存/导出批注图片、重做 (Redo)。
- 仅 x64 桌面可用；不支持 ARM64、Windows 7、Windows 10 早期版本（需要 PerMonitorV2；代码中 SetProcessDpiAwarenessContext 有旧系统兜底但 manifest 已声明 PMv2）。
- 应用不联网，除点击“检查更新”外没有网络访问；无遥测、无账户、无云端存储。
- 重新分发构建产物时请保留 LICENSE 与本说明。检查更新硬编码指向 Bai00904/Myclass 的 Releases；如果代码托管迁移到其它仓库，需要同步修改 src/platform/update_source.h 中的两个固定地址并重新构建。

## 与原 Myclass 文件夹的关系

原目录里只有一个单文件示例程序 Myclass.cpp（用 <random> 输出 10 个 1–55 随机数）以及 Visual Studio 工程与缓存。按照 task/goal.txt 的功能需求，本次已将其替换为根目录的 CMake C++23 工程（多模块、测试、CI、文档）；旧的 Myclass 工程、x64 中间产物与 .vs 缓存已移除。旧 VS 解决方案不再需要：用上面的 CMake 命令或 CMakePresets.json 即可在 Visual Studio 中生成解决方案并开发。

## 许可证

[MIT](LICENSE) © 2026 ClassWheel contributors。第三方图标来自本任务提供的参考素材；除此之外没有第三方依赖或捆绑库。
