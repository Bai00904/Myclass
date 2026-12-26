# GitHub 上传文件清单与发布说明

生成日期：2026-12-27。当前工作区 C:\Users\baiya\source\repos\myclass（尚未执行 git init / commit）。

## 结论速览

- **建议提交到 Git 的文件约 97 个**：源码、测试、CMake 工程、图标/示例名单、文档与截图、CI 配置、格式/静态分析配置、LICENSE、README、CHANGELOG。扣除 task/ 与 dist/ 与 .vs/ 后约 1 MB。
- **必须排除**：.vs/（约 86 MB 的 Visual Studio 缓存/索引）、dist/（桌面构建产物，约 740 KB）、build/、build-*/、所有 *.exe/*.pdb/*.obj/*.lib/*.ilk、本地数据目录（.devdata*/devdata*/preview-out/.preview）、日志与临时文件、CMakeUserPresets.json。这些都已经写入 [.gitignore](.gitignore)。
- **task/（4 个文件，约 48 KB）是可选档案**：原始 goal.txt / 高品质C++应用的特征.md / 参考.jpg / p1.png。参考图已在 assets/reference/ 有副本；README 提到 task/ 作为需求档案。若要公开仓库更干净，可在 .gitignore 加 /task/ 并同步删除 README 中的引用；若保留则会随 git add . 一起提交并保持 README 链接有效。
- **dist/ClassWheel.exe 不上传到 Git**，而应作为 **GitHub Release 资产** 附加到 tag（如 v1.0.0 等），或从 CI 的 ClassWheel-win-x64 artifact 下载。README 已改为把用户引导到 Releases 页面，不再依赖仓库里的 dist 链接。
- 所有文件都远低于 GitHub 100 MB 单文件限制，仓库约 1 MB，不需要 Git LFS。

## 1. 建议上传（源码仓库）

| 类别 | 路径 / 文件 | 数量与说明 |
| --- | --- | --- |
| 构建入口 | CMakeLists.txt、CMakePresets.json、cmake/cw_assets.h.in | 3 个文件；资源内嵌模板 |
| 应用源码 | src/（main.cpp、app/、core/、platform/、ui/） | 57 个文件；全部 .h/.cpp/.manifest/.rc；无构建产物 |
| 测试 | tests/test_main.cpp、test_core.cpp、test_platform.cpp、test_framework.h | 4 个文件 |
| 资源 | assets/icons/*.svg（9 个）、assets/roster.example.csv | 10 个源资源；运行时嵌入 exe，但源文件需提交 |
| 参考图 | assets/reference/reference-layout.jpg、ball-outline.png | 2 个，可选但建议保留（README/设计依据） |
| 文档 | README.md、CHANGELOG.md、docs/ARCHITECTURE.md、docs/VERIFICATION.md、docs/GITHUB_UPLOAD.md、docs/adr/0001..0004 | 必读与设计/验证记录 |
| 截图 | docs/screenshots/*.png（7 张） | README 在 GitHub 上需要它们才能正常显示预览图；docs 共约 432 KB |
| 仓库配置 | .gitignore、.clang-format、.clang-tidy、LICENSE、.github/workflows/ci.yml | LICENSE 为 MIT；CI 在 windows-latest 构建+CTest+上传 artifact |
| 原始任务资料（可选） | task/goal.txt、task/高品质C++应用的特征.md、task/参考.jpg、task/p1.png | 4 个文件，约 48 KB；是否公开原始作业文档由你决定 |

> .github/workflows/ci.yml 会被 GitHub 自动识别，push 后在 Actions 中运行（需要仓库开启 Actions）。

## 2. 不要上传（已被 .gitignore 忽略，或应放 Releases）

| 路径 / 模式 | 当前状态 | 原因 / 处理 |
| --- | --- | --- |
| .vs/ | 当前存在（约 86 MB，Visual Studio 打开工程生成） | 本机 IDE 缓存与索引；已在 .gitignore；不要提交 |
| dist/ | 当前存在 ClassWheel.exe（约 740 KB） | 构建产物；已在 .gitignore；作为 Release 附件上传，不进 Git |
| build/、build-*/、out/ | 当前已清理（构建后会生成） | CMake/MSBuild 中间产物；已在 .gitignore |
| *.exe、*.dll、*.pdb、*.obj、*.lib、*.exp、*.ilk、*.idb、*.tlog、*.lastbuildstate、*.recipe 等 | 构建时产生 | 二进制/编译产物；已在 .gitignore |
| .devdata/、.devtestdata/、devdata*/、/preview-out/、/.preview/ | 测试时产生，当前已清理 | 便携/测试数据与预览输出；已在 .gitignore |
| *.log、*.log.old、*.tmp、*.suo、.DS_Store、Thumbs.db、CMakeUserPresets.json | 本地/工具生成 | 已在 .gitignore |
| task/（若选择不公开） | 未被 .gitignore 忽略 | 需要手动 git rm -r --cached task 或加 /task/ 到 .gitignore；当前默认保留 |

## 3. 当前工作区数量（已排除 .vs 与 dist）

- 排除 .vs/、dist/ 后共 **101 个文件**；再排除 task/ 后 **97 个文件** → 这是推荐提交集合（约 1 MB）。
- 加上 task/ 的 4 个文件 = 101 个。
- 当前 .vs/ 约 86 MB、dist/ 约 740 KB，都不应进入 Git。

## 4. 推荐的首次上传命令

~~~powershell
cd C:\Users\baiya\source\repos\myclass
git init -b main
git add .
git status            # 确认没有 .vs/、dist/、build/、*.exe、*.log、.devdata 等
# 如果决定不公开 task/：在 .gitignore 加一行 /task/ 后再 git add .
git commit -m "Initial commit: ClassWheel v1.0.0"
git remote add origin https://github.com/Bai00904/Myclass.git
git push -u origin main
~~~

- 在仓库页面确认 Default branch 为 main。
- 打 tag 并发布 Release（例如 v1.0.0），把本地用该 commit 构建出的 dist\ClassWheel.exe 拖到 Release 的 Assets（名称可保持 ClassWheel.exe）。检查更新固定读取 https://api.github.com/repos/Bai00904/Myclass/releases/latest 并比较 tag_name（数字语义化版本），页面链接固定为 https://github.com/Bai00904/Myclass/releases。
- 之后每次 push 会触发 GitHub Actions：构建 Release、运行 CTest、上传 ClassWheel-win-x64 artifact。CI 工作流本身不执行 --self-test（它需要桌面与 UAC 批准）。
- 建议仓库设置：Description 可用“Windows classroom floating radial wheel (C++ / Win32 / GDI+)”，Topics 如 windows、cpp、win32、desktop-app、classroom、gdiplus；License 选择 MIT；不要提交任何密钥/令牌（项目没有）。

## 5. 上传前的可选检查

- git status --ignored 可看到被忽略的 .vs、dist、build、devdata 等；
- 不要在仓库里提交 task/ 中的原始“高品质C++应用的特征.md”等内部资料，除非你确认愿意公开；
- docs/VERIFICATION.md 含“CUA 授权不可用”等环境说明，若不想公开可精简后再提交（它是诚实的验证记录，建议保留）；
- README 中的截图链接为相对路径 docs/screenshots/...，提交截图后 GitHub 渲染才会显示图片。
