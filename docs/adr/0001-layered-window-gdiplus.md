# ADR-0001：Win32 分层窗口 + GDI+ 自绘

- 状态：已采纳（2026-12-27）
- 范围：UI 技术栈

## 背景

需求包括：置顶半透明悬浮球、非线性动画、任意形状/半透明交互、全屏透明批注层以及原生 Windows 设置窗口与托盘行为。目标是一个可开源、无第三方运行时依赖的轻量单 exe；原始工程是纯 Win32/C++，但只有控制台 <random> 示例。

## 选项

1. **Win32 + UpdateLayeredWindow（32bpp 预乘 alpha DIB）+ GDI+**（采纳）
2. Qt / wxWidgets：开发快，但引入较大依赖/部署体积，且透明置顶逐像素命中与跨窗口 Z 序仍需自定义。
3. WinUI 3 / WPF：现代 UI 但依赖 .NET / Windows App SDK；分层悬浮层（逐像素透明 + 无焦点 + 拖动）实现受限且发布复杂。
4. Direct2D / DirectComposition：渲染性能更强，但分层透明窗、文字、图标栅格化与 DPI 适配的样板代码更多；本应用每帧只有 6 个按钮和少量卡片，GDI+ 足够。
5. Electron / Web 技术：开发便利但运行体积、内存、启动时间与“C++ 应用”的要求不符。

## 决定

- 用 Win32 无边框 Popup + WS_EX_LAYERED / TOOLWINDOW / TOPMOST / NOACTIVATE 实现悬浮轮盘；
- 每帧把 GDI+ 抗锯齿绘制结果画入 32bpp 预乘 alpha 的 top-down DIB Section，再 UpdateLayeredWindow(ULW_ALPHA) 提交；完全透明的像素自动让鼠标穿透；
- 所有窗口/动画在 UI 线程由 SetTimer + GetTickCount64 驱动，不引入渲染线程；
- SVG 图标解析为 GDI+ GraphicsPath（运行时缓存路径），不从系统图标字体取字形，从而保证外观与提供的参考图标一致；
- 设置窗口使用标准 Win32 子控件（ListView、EDIT、BUTTON 等），以自绘背景/标题带 + 控件区域“卡片式”布局保持原生可访问输入行为（Tab、复制粘贴、颜色对话框）。
- 文本使用系统字体 “Microsoft YaHei UI”（回退 Segoe UI），跟随 DPI 调整字号。

## 后果

- 正面：整个应用只有一个 ~750 KB 的 exe，零第三方运行时依赖；可以精确控制每帧动画与透明混合；图标随 exe 内嵌，资源路径安全。
- 代价：需要在分层窗口里自行实现控件、命中测试、悬停、焦点语义与无障碍；GDI+ 的软件渲染没有 GPU 加速（当前帧规模下实测可用）；SVG 支持仅限本项目图标子集；Windows-only。
- 2026-12-27 追加：应用户反馈，悬浮球与展开背景由蓝色主题改为低饱和灰白半透明玻璃（alpha 约 0.70–0.81），深灰图标/文字与浅色文字覆盖；分层窗口、命中测试与动画机制不变，仅更换绘制常量与颜色覆盖。
- 后续如需要 Direct2D/DirectWrite 或可访问性增强，可保留同一命中测试与 Application 回调，仅替换绘制/控件层（参见 docs/ARCHITECTURE.md 的分层）。
