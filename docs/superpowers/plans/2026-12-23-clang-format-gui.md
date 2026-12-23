# Clang Format Tool Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [x]`) syntax for tracking.

**Goal:** 交付能管理独立项目、排除文件、选择工具与配置、批量格式化和验证执行记录的 Qt C++ 桌面程序。

**Architecture:** Qt Widgets 主窗口调用独立核心库；文件枚举和进程处理在 QtConcurrent 工作线程执行。每个项目独立 JSON，QSaveFile 原子写入。

**Tech Stack:** C++17、Qt 5.15.2 Core/Widgets/Concurrent/Test、CMake、MinGW 8.1。

**Spec:** ../specs/2026-12-23-clang-format-gui-design.md

## Global Constraints

- 中文 Windows 桌面界面；可由 Qt 5/6 通用 CMake 查找，但仅声明实际测试过的版本。
- 支持 .c/.cc/.cpp/.cxx/.h/.hh/.hpp/.hxx/.inl/.ipp；排除优先，递归收集去重。
- 不执行 shell 脚本、不下载工具、不监听保存；仅用户选择后点击执行。
- 项目记录相互独立；检查不能生成格式化成功历史。
- 界面不能阻塞；错误、取消、外部修改不写回，不生成成功记录。

## Review Focus

- 项目 JSON 损坏不能静默覆盖；存储测试覆盖无效 JSON。
- 源文件在格式化期间改变不能被覆盖；原生测试辅助进程制造竞争。
- 取消/超时/空输出不能记为成功；辅助进程集成测试覆盖。
- 排除目录路径前缀与 Windows reparse 入口不能误选；收集器测试覆盖边界。
- 同一路径配置内容改变、工具替换、父配置变化不能继续显示有效记录；格式化测试覆盖指纹失效。

## Task 1: 项目持久化与文件选择

Files: CMakeLists.txt、src/project.{h,cpp}、src/files.{h,cpp}、tests/test_core.cpp。

Interfaces: Project/FormatRecord；ProjectStore::load/save/remove；collectFiles(Project, QStringList, atomic_bool*)；isExcluded(Project, QString)。

- [x] 写测试：两个项目保存重读后工具和排除项各自不变；损坏 JSON 报错；删除项目不删除源码；排除 src/a 不排除 src/abc；重叠选择去重；项目外文件与链接跳过。
- [x] 编译并运行测试，确认缺失实现导致失败。
- [x] 实现最少核心类型、JSON 原子保存和目录边界检查。
- [x] 运行 core_tests，预期全部通过。

## Task 2: 格式化与验证

Files: src/formatter.{h,cpp}、tests/test_formatter.cpp、tests/fake_formatter.cpp。

Interfaces: Formatter::inspectTool(path, cancel)、Formatter::validateConfig(Project, cancel)、Formatter::process(Project, file, RunMode, cancel)。FileResult 返回当前格式状态、记录状态、详情与可选新记录。

- [x] 写真实工具集成测试：版本、中文空格路径、只读检查、格式化后合规、历史有效、源码/配置/工具改变后失效、无效配置保留原文件。
- [x] 写辅助进程测试：超时、取消、空输出、外部编辑、只读写入失败不产生成功记录。
- [x] 运行测试确认未实现失败；实现直接 QProcess 参数调用、有效配置指纹、成功后原子写回与记录。
- [x] 运行 formatter_tests，预期全部通过。

## Task 3: 中文桌面工作流

Files: src/main.cpp、src/mainwindow.{h,cpp}、tests/test_window.cpp。

Interfaces: MainWindow(dataDirectory)；对象名支持 Qt Test 控件查找；调用前两任务接口。

- [x] 写窗口测试验证无项目空态、已有项目恢复、项目切换配置隔离及异步处理到结果列表。
- [x] 运行测试确认缺失实现失败；实现项目新建/编辑/删除、工具候选、配置选择、文件树、排除列表、结果、进度与取消。
- [x] 工作线程串行处理，主线程保存记录，错误显示在结果与日志；运行中冻结项目设置。
- [x] 运行窗口测试及全部 CTest，预期通过。

## Task 4: 交付与独立检查

Files: README.md、scripts/build.ps1、scripts/package.ps1、.gitignore、examples/.clang-format。

- [x] 写中文构建、运行、操作、验证语义与限制说明；提供可重复构建与打包脚本。
- [x] Release 构建、CTest 全套，使用 windeployqt 部署 dist/ClangFormatTool。
- [x] 启动打包程序，保存并检查窗口截图；运行程序内 smoke 参数检查退出状态。
- [x] 使用新子代理进行一次整体代码审查；重要缺陷补回归测试并修复，完整套件再次通过后交付。

## 执行记录

当前目录没有 Git 仓库；直接在指定工作目录实现，不执行依赖 Git 的任务脚本或提交。用户已明确授权“开始构建”，本计划沿用已批准设计并直接执行，无需重复审批。

Pre-flight: Task 2 consumes Project/FormatRecord from Task 1; Task 3 consumes both core modules. Interfaces are aligned.

Task 1: complete — core_tests: 8 passed / 0 failed，包含真实 Windows junction。
Task 2: complete — formatter_tests: 16 passed / 0 failed，真实 23.1.8 与原生失败模拟进程。
Task 3: 界面功能完成，核心三项 UI 流程通过；新增项目增删与取消回归验证中。
Task 3: complete — 全部 CTest 3/3 通过，含项目新建/编辑/删除、排除增删和 UI 取消。
验证环境调整：Qt 5.15.2 的 offscreen 插件在 QMessageBox::showEvent 中崩溃，同一用例使用 Windows 原生平台通过。Windows UI 测试改用原生平台，避免将无界面插件缺陷误当产品缺陷。
打包调整：本地 Qt 5 MinGW 的 windeployqt 将 release 插件识别为 debug，拒绝部署；通过 objdump 核对实际依赖后，提供所需 Qt Widgets DLL、MinGW 运行库和 qwindows 插件的显式复制回退，并使用 qt.conf 固定到包内插件目录。

## 整体审查与修正

- 独立子代理完成只读审查，发现 JSON 结构损坏保护缺失及逐文件记录保存占用 GUI 线程。两项均复现后修复。
- JSON：5 个结构损坏用例先全部失败，加入字段验证与覆盖前检查后全部通过；原始损坏字节保留。
- GUI：4 万条历史记录的真实存储回归，原实现最大事件停顿 585 ms；保存移到工作线程后为 18 ms，低于测试门槛 200 ms。逐文件原子保存仍会随历史规模增加耗时，但不再在 GUI 线程进行序列化与磁盘写入。
- 已明确的限制：文件最后检查与原子提交之间不是跨进程事务，不能完全阻止第三方编辑器在极短窗口内并发保存。实现保留写前二次检查和原子保存，说明中准确限制承诺，不引入未经用户要求的跨编辑器锁或备份机制。
- 未推断其他机器兼容性：当前验证范围为本机 Windows x64 / Qt 5.15.2；Qt 6 仅配置支持，未验证。

Task 4: complete — 最终 Release 编译成功，CTest 3/3 通过（9.36 秒）。运行包重新生成；移除 Qt/MinGW 开发目录 PATH 后，包内 clang-format 报告 23.1.8，主程序带项目启动截图验证成功，退出码 0。

交付：dist/ClangFormatTool/ClangFormatTool.exe、dist/ClangFormatTool-win64.zip、README.md。界面完整流程截图位于 test-results/window.png，运行包启动截图位于 test-results/packaged-startup.png。

