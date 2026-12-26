# 架构与状态机

## 1. 分层与依赖方向

~~~
                 ┌──────────────────────────────┐
                 │           ClassWheel.exe     │
                 │  main.cpp + Application      │  组合根：解析参数、装配依赖、消息循环
                 └──────────────┬───────────────┘
                                │
      ┌─────────────────────────┼──────────────────────────┐
      ▼                         ▼                          ▼
┌───────────────┐     ┌─────────────────────┐     ┌──────────────────┐
│ classwheel_ui │ ──▶ │ classwheel_platform │ ──▶ │ classwheel_core  │
│ 窗口 / 绘制   │     │ Win32 / WinHTTP     │     │ 纯 C++ 领域逻辑   │
└───────────────┘     └─────────────────────┘     └──────────────────┘
~~~

依赖只向右，无循环。core 不包含任何 Windows 头文件，因此可以在无界面/CI 环境单独测试；platform 封装句柄、文件、注册表、进程与 HTTP；ui 只关心窗口、绘制和输入；app 负责把业务动作接到窗口回调，并处理跨窗口的 Z 序（z-order）与模态点击层。

| target | 内容 | 关键文件 |
| --- | --- | --- |
| classwheel_core | Roster、DrawSession、AnnotationDocument、AppConfig、Version/Release 解析、缓动与展开时序 | src/core/ |
| classwheel_platform | AppPaths、原子文件 IO、日志、开机自启动、进程清理、单实例、WinHTTP 更新客户端、固定更新源常量、RAII 句柄 | src/platform/ |
| classwheel_ui | LayeredCanvas、SVG 图标渲染、WheelWindow、AnnotationOverlay、DismissCatcher、SettingsWindow、TrayIcon、应用图标 | src/ui/ |
| ClassWheel.exe | wWinMain、参数解析、Application 协调者、清单与版本资源 | src/main.cpp、src/app/ |
| classwheel_tests / classwheel_platform_tests | CTest 单元测试 | tests/ |

## 2. 核心领域模型

- **Student**：id、name、weight（正数）。
- **Roster**：不可变值对象。from_csv / from_students 返回 std::expected<Roster, std::vector<RosterProblem>>；校验失败会一次性返回带行号的问题列表。to_csv 带 UTF-8 BOM，支持引号转义。
- **DrawSession**：population（名单副本）+ remaining（本轮临时列表）。draw(rng) 对剩余学生的权重构造 std::discrete_distribution<std::size_t>，抽中者从 remaining 移除；非正权重按 0 处理，若剩余全为非正权重返回 nullopt（不抽人）。reset() 恢复完整名单。**重置时机**：Application 在轮盘收起完成回调中调用 reset()；WheelWindow 在一次 draw 后若发现 remaining 为空，也会立即 reset()（“抽完时重置”），并在 begin_roll 发现空列表时兜底 reset。
- **AnnotationDocument**：strokes + 撤销快照栈。add_stroke / clear 在变更前把当前 strokes 快照压栈，undo() 弹出并恢复。因此撤销能恢复被清屏清掉的整批笔迹；快照上限 64，超过时丢弃最旧。空笔迹和空清屏不产生历史步骤。
- **AppConfig**：6 个调色盘色值、3 档粗细、当前颜色/粗细索引、悬浮球位置（可选）、下课确认开关、**wheel_scale**（悬浮球与圆盘大小比例，0.4–1.0，默认 0.5 = 完整尺寸的一半）。更新源不是配置：它固定为 src/platform/update_source.h 中的 Bai00904/Myclass Releases（旧配置里的 update.endpoint 会被忽略）。paint 只读它；设置窗口通过回调提交新值；WheelWindow 的调色盘点选也会直接更新 active_color/active_width 并触发保存。
- **Roster 更新链**：SettingsWindow 构造候选 vector<Student> → Roster::from_students 校验 → Application::apply_roster_from_settings 原子写 roster.csv → 更新 roster_ → session.set_population()（即重置临时列表）→ SettingsWindow 自身副本更新。

## 3. 窗口、Z 序与输入路由

| 窗口 | 样式 | 位置/大小 | 可见时机 | 主要职责 |
| --- | --- | --- | --- | --- |
| WheelWindow | WS_POPUP，WS_EX_LAYERED / TOOLWINDOW / TOPMOST / NOACTIVATE | 逻辑 600×700，悬浮球中心固定在画布 (300,480)；物理尺寸乘 DPI | 始终显示 | 悬浮球、轮盘、图标/标签、调色盘、抽号卡片、全部动画 |
| AnnotationOverlay | WS_POPUP，分层置顶、NOACTIVATE | 整个虚拟桌面（物理像素） | 进入批注状态时 | 显示全部笔迹并接收画线输入 |
| DismissCatcher | WS_POPUP，分层(alpha=1/255)置顶 | 整个虚拟桌面 | 抽号卡片展示期间 | 接收“任意位置点击”，回调 wheel.dismiss_roll() |
| SettingsWindow | 普通应用窗口 WS_OVERLAPPED / CAPTION / SYSMENU / MINIMIZEBOX / CLIPCHILDREN | 逻辑 760×740（按工作区等比缩小以适配小屏） | 从轮盘或托盘打开；关闭/最小化只隐藏 | 名单编辑、调色盘、自启动、更新检查 |

- **透明穿透**：WheelWindow 每个透明像素 alpha=0；分层窗口的鼠标命中基于 alpha，因此画布中大部分空白区域会把鼠标让给下方窗口；展开后的轮盘/调色盘/卡片区域才接收点击。无系统级全局鼠标钩子。
- **批注层的上下关系**：进入批注时先 ShowWindow(overlay)（它成为置顶带最前），随后立即 SetWindowPos(wheel, HWND_TOPMOST) 把轮盘重新抬到批注层之上。所以点击轮盘按钮、调色盘不会画线；离开轮盘后点击才落到 overlay 上。
- **抽号模态**：begin_roll() 触发 Callbacks::on_modal_begin → Application 调 DismissCatcher::show_above_all()（HWND_TOPMOST 插到顶），因此它同时在轮盘与批注层之上。结果展示期间任意鼠标按下都会被 DismissCatcher 消化并调用 wheel.dismiss_roll()；dismiss_roll 触发 on_modal_end 隐藏它。若动画尚未结束就被点击，则取消本次抽取，不从临时列表删人。
- **设置窗口与批注**：打开设置先 dismiss roll、退出批注状态并隐藏批注层。设置关闭/最小化只是 SW_HIDE；再次显示时重新同步自启动复选框。
- **托盘图标**：由 Application 创建，回调窗口是 WheelWindow；WheelWindow 的 WndProc 把 WM_APP+0x51 交给 TrayIcon::handle_message。注册了 "TaskbarCreated" 广播消息，Explorer 重启后重新 NIM_ADD。菜单项返回后按 TPM_RETURNCMD 的结果分派“打开设置/退出”。
- **第二实例**：命名互斥体 Local\ClassWheel.SingleInstance...；非首个实例向已有 WheelWindow 发送注册消息 ClassWheel.ShowSettingsMessage，已有实例打开设置窗口。

### 坐标与 DPI

- WheelWindow 用 GetDpiForWindow 获取 scale（1.0 = 96 DPI）；画布、按钮、图标、字体都以逻辑单位 × scale 绘制。收到 WM_DPICHANGED 后重建画布并继续以 **物理像素** 的 ball_center 为锚点重排，把窗口仍放在原显示器位置。
- 位置配置保存的是悬浮球中心的屏幕物理像素；clamp_ball 用 MonitorFromPoint + GetMonitorInfo(rcWork) 防止拖出工作区。默认位置靠右（为轮盘 + 阴影预留宽度），垂直约 62% 处。
- 批注笔迹坐标是虚拟桌面的物理屏幕像素；线的粗细在按下时按笔尖所在显示器的有效 DPI 从逻辑像素换算成物理像素。
- 设置窗口按 min(DPI 缩放, 工作区适配比例) 统一缩放内部布局和字体，WM_DPICHANGED 时重排；它不用分层窗口，子控件为标准 Win32 控件（ListView、EDIT、BUTTON、STATIC）。

## 4. WheelWindow 状态机

~~~
                 click ball (not drag)                 animation done
  ┌───────────┐ ───────────────────────▶ ┌───────────┐ ─────────────▶ ┌──────────┐
  │ Collapsed │                            │ Expanding │                │ Expanded │
  └───────────┘ ◀─────────────────────── └───────────┘                └──────────┘
        ▲                 click center / animation done                  │  ▲
        │                                                               │  │
        │                        ┌────────────┐  ←── click center ──────┘  │
        └─────────────────────── │ Collapsing │ ◀───────────────────────────┘
                                 └────────────┘      （点击球体则回到 Expanding）
~~~

- Collapsed：只画悬浮球（随手势/悬停 hover 略放大；按下略缩小）；鼠标在球上按下后超过阈值进入拖动，实时更新 ball_center 并重绘；松手（未拖动）展开。
- Expanded：绘制圆盘、六个按钮、标签、中央返回按钮；若处于批注状态且无抽号卡片则显示调色盘；若 roll.active 则显示抽号卡片（压在调色盘位置上，所以批注状态下抽号时调色盘暂时隐藏，关闭结果后恢复）。
- 动画中（Expanding / Collapsing）：忽略按钮按下，只重绘；定时器由 sync_timer 统一管理（SetTimer 15 ms，只在需要逐帧时运行）。计时都基于 GetTickCount64 的真实经过时间，掉帧时不会“越拖越长”。
- 关闭主窗口只发生在应用退出时（WM_DESTROY 里 PostQuitMessage）。

### 动画时序（core/animation.h 中的 UnfoldTiming）

| 参数 | 默认值 | 说明 |
| --- | --- | --- |
| item_ms | 420 | 单个按钮从中心飞到轨道位置 |
| stagger_ms | 46 | 顺时针展开时相邻按钮的启动间隔 |
| disc_ms | 440 | 圆盘 scale 从 0 到 1（easeOutBack，轻微过冲） |
| close_ms | 330 | 单个按钮飞回中心 |
| close_stagger_ms | 46 | 逆时针收起时相邻按钮的启动间隔 |
| close_disc_ms | 400 | 圆盘收缩 |

展开顺序 **opening_order = {0,1,2,3,4,5}**（顶部 -90° 起，每 60° 顺时针）；收起顺序 **closing_order = {0,5,4,3,2,1}**（顶部先动，再左上、左下、底部、右下、右上，即逆时针）。展开的延迟 = index × stagger；收起的延迟 = close_rank(index) × close_stagger（close_rank: 0→0，其余 6-index）。这些顺序与时序由 test_core.cpp 断言。

按钮的具体缓动（WheelWindow::render）：
- 展开：局部 p = clamp((elapsed - delay)/item_ms)；半径系数 = easeOutBack(p, 1.5)，scale = 0.3 + 0.7×easeOutCubic(p)，alpha = clamp(p×1.8)。
- 收起：局部 p = clamp((elapsed - delay)/close_ms)；半径系数 = 1 − easeInBack(p, 1.45)（先略向外再加速回中心），scale = 1 − 0.68×easeInCubic(p)，alpha = 1 − easeInCubic(p)。
- 圆盘展开：easeOutBack(p,1.05) ×（440 ms）；圆盘收起：1 − easeInOutCubic(p)。悬浮球在展开时 55% 圆盘时长内淡出；收起末段 65% 淡入并回到 scale 1。

总时长 = max(disc_ms, 5×stagger + item_ms) = 650 ms（展开）；max(close_disc_ms, 5×close_stagger + close_ms) = 560 ms（收起，按核心测试的 UnfoldTiming 默认值）。

### 命中测试（hit_test）

输入是客户区物理像素，除以 DPI 后换算到逻辑坐标：

1. Collapsed：距中心 (300,480) ≤ ball_radius(s) + 1.5 → Ball；其余 Background（被窗口 alpha 0 区域穿透）。s = clamp(config.wheel_scale, 0.4, 1.0)。
2. Expanding / Collapsing：全部 Background，不响应点击。
3. Expanded 且批注中且没有抽号卡片：先判断调色盘矩形 (174..426, palette_y(s)..palette_y(s)+166)，其中 palette_y(s)=480−168s−12−166；色块中心 = (174+50+76×列, palette_y(s)+54+34×行)，命中半径 21；粗细点 = (174+50+76×列, palette_y(s)+133)，命中半径 19。面板内空白也返回 Background（吞掉，避免误触下方 overlay）。调色盘与抽号卡片保持可读的固定尺寸，位置随轮盘大小变化。
4. 六个操作按钮：中心 = (300,480) + 112s×(cos,sin)(-90°+60°i)，命中半径 29s+2.5。禁用的按钮（撤销/清屏）会返回 Action，但 hover 不显示手形、按下不响应。
5. 中央按钮：距中心 ≤ 26s+3.5。
6. 其他 → Background。

按下只在可操作命中上 SetCapture；鼠标松开时重新 hit_test，只有仍在同一命中上才 activate（防止按下后拖走误触）。WheelWindow 的鼠标回调通过 Callbacks 把动作交回 Application；按钮可用性由 is_action_enabled 查询 AnnotationDocument。

### 抽号动画（RollState）

- kRollTotalMs = 2600，kHighlightMs = 600。
- 开始时把 2600 ms 内的切换时刻排成递增序列：从 46 ms 间隔起，每次 ×1.115，直到剩余 < 160 ms（切换节奏越来越慢）。每个切换点从当前 remaining 中均匀随机选一个且避免与上一个相同（候选仅用于视觉）。
- 计时器每 tick：把经过的切换点全部消费（用 while）；elapsed ≥ 2600 时调用 session.draw(rng) 做真正的加权不放回抽取，写入 result、settled=true、settled_ms=now；若此时 session 为空就立即 reset()。之后卡片保留到被点击。
- 卡片绘制：白色圆角卡片 + 阴影；标题“正在抽取…”/“抽取结果”；姓名自动缩字号（27→15 逻辑 px）适配宽度；编号行与提示行。0.6 s 高光期间：卡片先画一条 -18° 的斜向白色渐变扫光（在文字之下，文字保持清晰），再叠金色描边 + 白色外描边，强度 sin(π×progress)；结束后保留浅色细边。
- 卡片弹出位置：popup_bottom(s)=480−112s−29s−8，popup_y(s)=popup_bottom(s)−132，x=165..435，在顶部按钮正上方；调色盘 y=palette_y(s)。两者不同时显示。默认 s=0.5 时：弹卡矩形 (165,270)-(435,402)，调色盘 (174,218)-(426,384)；s=1.0（完整尺寸）时回到 (165,196)-(435,328) 与 (174,134)-(426,300)。
- 活动计时器只在状态需要时运行：有展开/收起动画，或抽号未结束/高光未结束（settled_ms + 680ms 内）。稳定状态（收起或展开静止、没有抽号）没有常驻定时器轮询。

### 可调大小（config.wheel_scale，默认 0.5）

- 所有轮盘元素都以“完整尺寸”(s=1.0) 为基准：球半径 31、圆盘半径 168、轨道 112、按钮半径 29、中央按钮 26、图标高度 30/27/28/23/32/28、标签偏移 41；绘制与命中测试统一调用 ui/theme.h 中的 ball_radius(s)/wheel_radius(s)/orbit_radius(s)/action_radius(s)/center_radius(s) 等纯函数。
- 默认 s=0.5：球半径 15.5、圆盘 84、轨道 56、按钮 14.5、中央按钮 13、图标高度减半、标签字号 10.5（有 9px 下限，避免小尺寸下不可读）；s=1.0 即上一版灰白完整尺寸。设置窗口“外观与调色盘”区域提供 40%–100% 的 Trackbar，拖动时通过 WM_HSCROLL 立即把新比例写入 AppConfig（同时落盘 config.ini 的 wheel.scale=）。
- 调色盘/抽号卡片尺寸不缩放，位置由 palette_y(s)、popup_y(s) 动态贴到当前轮盘上方；clamp_ball 也按当前 s 计算四边安全区（上方要容纳调色盘/弹卡、下方容纳圆盘+阴影），放大后自动把悬浮球挪进安全区并保存位置；WheelWindow::invalidate() 通过 applied_scale_ 检测大小改变后调用 sync_scale_change()。

### 灰白半透明主题

悬浮球与展开圆盘都是低饱和中性灰白玻璃：线性渐变从近白 (alpha 约 0.78–0.81) 过渡到浅灰 (alpha 约 0.70–0.73)，配白色高光渐变、深灰细描边和柔和软阴影；图标/按钮改为深灰图形 + 白色半透明按钮，标签用深灰文字 + 浅色投影。极简测量环境（125% DPI）下展开帧耗时约 31–47 ms（GDI+ 软件绘制），收起帧约 16 ms（缓存字体后）；动画基于真实经过时间，不会因为帧率波动而改变时长。

## 5. 绘制管线

- LayeredCanvas 创建一个与屏幕兼容的内存 DC + 32bpp **top-down** DIB Section，绑定为 PixelFormat32bppPARGB 的 GDI+ Bitmap 与 Graphics。
- 每帧：begin_frame() 清为全透明、重置变换/裁剪；各模块用 GDI+ 抗锯齿画路径、线性渐变、PathGradientBrush 软阴影、文字与内嵌 SVG 图标；present() 调 UpdateLayeredWindow(..., ULW_ALPHA) 一次性提交并定位窗口。没有闪烁，也没有 GDI+ 与 GDI 的逐帧 HDC 切换（只有设置窗口的 PrintWindow 预览会用 GDI 的 DC）。
- 圆盘/悬浮球高光采用覆盖整个形状的线性渐变（顶亮底透明）；避免“局部矩形越过渐变终点”在 GDI+ 中留下的亮线伪影。
- 图标由 SvgIcon 解析项目内 SVG：支持 M/L/H/V/C/S/Q/T/Z、相对/绝对坐标、隐式重复参数、<g> 的 translate/scale/matrix/rotate、fill/stroke/fill-opacity/stroke-opacity/stroke-width 继承、<text>/<tspan>。SVG 坐标经 Affine 矩阵映射到目标像素。解析成果预加载并缓存；渲染时每帧重新用 GDI+ 填/描路径（图标很小，开销可控）。
- 文字：MS “Microsoft YaHei UI”（回退 Segoe UI），GDI+ DrawString；小尺寸提示用 Alpha 抗锯齿，设置窗口用 ClearType。
- 预览：LayeredCanvas::save_png 用 GDI+ PNG 编码器保存最近一帧；设置窗口用 PrintWindow(PW_RENDERFULLCONTENT) 打印到临时画布、fill_alpha(255) 后保存。
- 批注层输入：AnnotationOverlay 每帧清空后调用 fill_alpha(1)，把整层 alpha 设为 1/255。这样既近乎不可见，又能让分层窗口的 alpha 命中测试把整个虚拟桌面的鼠标按下/拖动送进批注层（alpha=0 的空白区域会穿透点不到，这是曾经手动批注失效的根因）。

## 6. 并发、生命周期与异常安全

- 仅 UI 线程创建/访问窗口、GDI+ 对象、AppConfig、Roster、DrawSession、AnnotationDocument；它们没有共享锁需求。
- **UpdateClient** 是唯一的后台线程（std::jthread）：check_async 接收 HWND + 消息号 + 地址；worker 用 WinHTTP 同步获取（Connect/Send/Receive 超时 5/8/8/12 s），完成后把结果放进带互斥锁的 SharedState，再 PostMessage(notify) 给设置窗口。UI 收到通知后 take_outcome()。UpdateClient 析构时 request_stop + join；重复检查在 busy 时忽略（按钮也被禁用）。
- **日志**：全局互斥锁保护的追加流；每行 timestamp + level + message，并同时 OutputDebugStringA；读取时按时间格式可追踪。>2 MB 启动时轮转成 .classwheel.log.old。
- **RAII**：UniqueHandle<Traits> 统一管理内核句柄（文件、互斥体、令牌、进程、注册表键、WinHTTP 句柄）；LayeredCanvas 管理 DC/HBITMAP/GDI+；Application 用 unique_ptr 持有窗口；SettingsWindow 的字体、画刷在析构/重建前显式释放。没有裸 new/delete/malloc/free，也没有需手工 close 的未封装资源路径。
- **文件修改**：write_text_file_atomic 先写 <path>.tmp（CreateFileW CREATE_ALWAYS → WriteFile 循环 → FlushFileBuffers），关闭句柄后 MoveFileExW(REPLACE_EXISTING | WRITE_THROUGH) 替换；任何一步失败返回带 Win32 错误码的中文可读消息，调用方保留旧值并呈现给用户。
- **错误处理**：核心解析返回 std::expected 或带 warnings 的解析结果；文件/网络错误转换成 UI 可展示的说明并写日志；启动时的致命错误（无法创建数据目录、GDI+ 初始化失败、主窗口创建失败）用 MessageBox 说明并返回非零码；设置保存失败会回滚内存配置或保留旧名单；读取配置的非法单项逐个 warning 并回退默认值。
- **退出顺序**：托盘“退出” → Application::request_exit：保存 ball_center 配置、移除托盘、PostQuitMessage → 消息循环结束 → cleanup：保存配置（若尚未）、销毁设置（join 更新线程）、销毁 catcher/overlay/wheel、销毁自建 HICON、GDI+ Shutdown、互斥体释放、日志关闭、CoUninitialize。自定义图标仅销毁自己创建的（LoadIcon 回退的系统图标不销毁）。

## 7. 数据与资源

- 路径解析见 platform/paths.cpp：%APPDATA%\ClassWheel\{config.ini,roster.csv}；%LOCALAPPDATA%\ClassWheel\logs\classwheel.log。环境变量 **CLASSWHEEL_DATA_DIR** 存在时改为该目录（配置、名单、logs 子目录）；用于便携与测试。
- 首次运行：写默认 config.ini 与来自内嵌 assets/roster.example.csv 的样本名单（带 BOM）。
- 名单解析失败：记录错误日志，在内存中使用内嵌示例名单（不覆盖用户原文件），启动完成后用 MessageBox 告知并在设置里修复；后续设置保存会覆盖成新的有效名单。
- 自启动：当前用户 HKCU Run 值 ClassWheel = "\"<exe path>\" --autostart"。程序不依赖 --autostart 参数做不同行为（启动后照常显示悬浮球），仅作为标记。is_enabled 只检查该值存在且为 REG_SZ/REG_EXPAND_SZ。
- 图标与示例名单在 CMake 配置阶段嵌入 cw_assets.h；assets/ 仅作为源资源保留。参考图在 assets/reference/ 与 task/ 中。

## 8. 构建与测试

- 资源生成：CMake file(READ) 读 SVG / CSV，configure_file 填 cw_assets.h.in；使用原始字符串字面量，不引入外部资源系统。
- /W4 /permissive- /WX /utf-8 /Zc:__cplusplus /EHsc；静态 MSVC 运行库（/MT，Debug 为 /MTd）。Windows 库：gdiplus、user32、gdi32、advapi32、shell32、ole32、shcore、dwmapi、winhttp、comctl32、comdlg32。清单由 app.rc 内嵌（/MANIFEST:NO 防重复）。
- **权限模型**：app.manifest 声明 requestedExecutionLevel=requireAdministrator（+ uiAccess=false），启动时由 UAC 提权（未确认则不启动）；程序不创建额外提权辅助进程。管理员权限使“一键下课”可结束普通用户的前台应用以及被 UAC 提权的前台应用；系统/服务账户、其它会话与保护映像仍按 platform/process_cleanup.cpp 的规则跳过。自启动 HKCU Run 仍在当前用户下，登录时会弹 UAC。开发模式 --self-test / --preview 同样继承此清单要求。
- CTest：classwheel_core_tests（16 个用例）与 classwheel_platform_tests（3 个用例）。应用内 --self-test 通过 SendMessage 驱动真实窗口过程，覆盖 34 项（含大小滑块；详见 docs/VERIFICATION.md）；--preview 输出 7 张 PNG 用于视觉审查。
- CI：.github/workflows/ci.yml 在 windows-latest 用 VS 2022 生成器配置、构建（/WX）并运行 CTest。

## 9. 扩展指引

- **新增轮盘功能**：核心常量 kActionCount 在 core/animation.h，WheelWindow 的 kActionLabels / kIconHeights / kActionAngleDeg 数组与 Application::handle_wheel_action 的 switch 需同步；调色盘/命中测试按角度数组自动适配（60° 间隔与 6 个元素是当前假设，改变数量时需调整几何）。
- **新增配置项**：在 core/config.h/.cpp 的 AppConfig、parse_config、serialize_config 加键并补测试；UI 只用 AppConfig 的字段即可自动跟随。
- **更换图标**：替换 assets/icons/*.svg，保持文件名与 viewBox；重新 CMake 配置即可嵌入。SvgIcon 只支持本文件列出的 SVG 子集，新图标若含 arc/clipPath/渐变需扩展解析器或先转成路径。
- **改调色盘/布局/大小范围**：ui/theme.h 的 kCenterX/kCenterY 与 ball_radius(s)/wheel_radius(s)/orbit_radius(s)/action_radius(s)/center_radius(s)/palette_y(s)/popup_y(s) 等比例函数是唯一的逻辑坐标源；core/config.h 的 AppConfig::kWheelScaleMin/Max/Default 与 theme.h 的范围常量保持同步。命中测试与绘制共用这些函数（调色盘中心另有 swatch_center_px/width_dot_center_px 辅助函数），改动时保持两者一致并重跑 --preview（可改临时数据目录的 config.ini wheel.scale 检查 40%/50%/100% 三档）。
