# ADR-0003：数据与资源策略

- 状态：已采纳（2026-12-27）
- 范围：配置、名单、日志、图标资源的打包与持久化

## 背景

应用需要修改名单/调色盘、记住悬浮球位置、写日志、开机自启动，并且在开源分发时希望是“下载一个 exe 就能跑”。同时开发/视觉回归测试不应依赖屏幕截图权限，也不能污染真实用户配置。

## 决定

1. **用户数据放标准位置**：配置与名单在 %APPDATA%\ClassWheel（roaming，roster.csv 可被用户随时编辑），日志在 %LOCALAPPDATA%\ClassWheel\logs。SDK 用 SHGetKnownFolderPath(FOLDERID_RoamingAppData / LocalAppData) 解析，失败回退 %APPDATA% / %LOCALAPPDATA%。
2. **便携模式**：读取环境变量 CLASSWHEEL_DATA_DIR；存在时配置、名单、logs 都放在该目录。用于绿色运行与自动化测试（本次自测/预览就通过它隔离数据）。
3. **原子写 + 容错解析**：所有文本写入走同目录 .tmp + FlushFileBuffers + MoveFileExW(REPLACE_EXISTING|WRITE_THROUGH)；config 解析对未知/非法键只记 warning 并回退默认值；roster 解析严格校验并给出行号，解析失败时保留原文件、内存用内嵌示例名单并在界面警告，避免把用户文件改坏。
4. **资源内嵌**：在 CMake 配置阶段读取 assets/icons/*.svg 与示例名单，configure_file 生成 cw_assets.h（原始字符串字面量）。程序不扫描 assets 目录；SVG 在启动时解析到 GDI+ 路径并缓存；托盘/窗口图标用同一份 SVG 现场渲染 HICON。assets 仅保留源文件与参考图（便于美术修改/Code Review）。
5. **不持久化批注笔迹**：当前需求仅要求“隐藏但留有记录”，在本次运行的内存文档中保留（含撤销历史）。重启清空可避免写入私人屏幕内容，也减少文件格式演变负担。若未来需要持久化，应单独设计带版本的格式与敏感数据说明。
6. **自启动只写当前用户 HKCU Run 值 "ClassWheel"**，不改 HKLM/服务/计划任务；关闭只删除该值，卸载说明在 README。
7. **无第三方依赖/无遥测**：不引入网络库（WinHTTP 为系统组件），不发送任何数据；唯一可选的网络访问是用户点击“检查更新”时请求固定地址 https://api.github.com/repos/Bai00904/Myclass/releases/latest（页面链接固定为 https://github.com/Bai00904/Myclass/releases），不接受用户输入或其它来源。

## 后果

- 单一 exe 可复制运行，但用户数据在 AppData 中，卸载程序不会自动删除（README 说明数据路径）。
- 图标更新需要重新配置 CMake（configure_file 会追踪输入文件）；运行时不支持热替换。
- 若将来改用非字符串/二进制图标或字体资源，需要把嵌入机制从 raw string 扩展为资源脚本/RCDATA，并保持 CMake 生成流程。
