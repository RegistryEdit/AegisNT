# Debugger 工作台

默认页面已改为 CE 工作台：内存扫描、地址表、进程调试、指针和脚本。Qt 页面及弹窗统一 QFluent 样式，ImGui 使用同一控制器。使用方式、兼容范围、后端状态与验证命令见 [CE 工作台说明](Source/Debugger/Workbench/README.md)。

**下面内容属于“高级分析”面板**，包括 Dump、Ghidra 和内核 VT 研发能力；不要将其全停能力与主页面的 Windows 进程暂停混为一谈。当前 Ring0Core 生产内存设备探测返回 Windows 577，尚未验通实际驱动读写。真实 x64/WOW64 测试使用显式 Windows 测试适配器。

Qt 与 ImGui 使用同一个 Debugger 控制器、会话和快捷键。入口保留原有页面编号：Qt 的 **Kernel → Execution**、ImGui 的 **Tools → Kernel → Debugger**。页面切换和渲染器切换不自动断开会话。

## 当前交付边界

| 功能 | 当前状态 |
| --- | --- |
| Dump 调试 | 可打开本地 Windows Dump，查看实际寄存器、反汇编、内存、模块、CPU 和标准调用栈；缺页和缺符号明确报错。 |
| 模块分析 / F5 | 使用私有 Ghidra 12.2 + JDK 25 处理实际捕获的模块字节，支持函数、字符串、已分析代码的交叉引用、CFG 和真实反编译结果。 |
| 本机内核调试 | 查询现有 `Ring0Core.sys` 的版本化就绪状态；未通过硬件前置条件时保持未武装，按钮不伪装成可用。 |
| 软件 / 硬件断点 | 已有类型化界面、驱动协议、INT3 补丁组合模型、DR 寄存器模型、单步事务和共享 VT 分发接点；**尚未完成本机硬件断点安装、停机与恢复验收**。 |
| 远程调试 | 已删除。无远程后端、KD 连接字符串或原始 DbgEng 命令旁路。旧远程配置归档后移出可选列表。 |

本机后端只使用 **Ring0Core.sys 内的同一套 VT 引擎**，不新建独立调试驱动，也不启动第二套 VMX。`staged` 仅表示断点请求已进入模型，不能解释为 `installed`。驱动编译、模型测试通过均不等于真实本机停机测试通过。

## 构建

```powershell
.\build_static.ps1 -Stage app
```

产物为 `Bin/Static/AegisNT.exe`、`AegisNT.dll` 和旁边的 `Debugger/`。单独构建调试器组件：

```powershell
.\build_debugger.ps1 -OutputDirectory .\Bin\Static\Debugger
```

该步骤构建 helper，部署匹配的私有 DbgEng/DIA，并调用 `Tools/DebugAnalysis/prepare.ps1` 编译和部署私有 Ghidra/JDK。下载版本与 SHA-256 固定在 `Tools/DebugAnalysis/dependencies.json`，缓存位于 `out/debugger-analysis-deps`。不需要系统 Java、IDA 或全局 COM 注册。

`-SkipAnalysis` 适合明确只构建 Dump 检查器的场景；没有 `Debugger/analysis` 时 F5 会报告运行时缺失，而不是返回伪代码。发行时保留 Ghidra/JDK 的许可证和第三方清单。

## 如何使用 Dump 工作台

1. 选择 **Kernel Dump**，浏览一个已有的 `.dmp` 文件，再连接。Dump 不加载驱动、不恢复执行，也不修改原文件。
2. 按需设置符号路径，例如 `srv*C:\Symbols*https://msdl.microsoft.com/download/symbols`。首次下载 PDB 需要网络；符号查询不会开启远程调试。
3. 上方查看反汇编和寄存器，下方查看 Hex/ASCII 内存及栈；双击模块、函数、栈帧或交叉引用跳转。`Ctrl+G` 可输入地址或符号。
4. 在模块列表选择一个模块并分析，再从函数列表选择函数。按 **F5** 显示真实反编译结果；**CFG** 显示该函数的基本块和分支，**Xrefs** 查看已分析代码中的引用，字符串页支持文本搜索。
5. 分析耗时较长时使用 **取消分析**。取消走独立控制通道，不排队等待主引擎锁。继续操作会按需要重建分析进程。
6. 注释、标签、布局和本地配置保存在应用自身目录的 `Data/Debuger/workspace.json`；DLL 形态使用 DLL 所在目录。不要将工作台缓存当成原始 Dump 的替代品。

分析器按模块虚拟地址导入实际读取到的字节，不把内存镜像当成磁盘 PE 导入，也不拿磁盘文件补齐缺页。每模块实际字节上限 64 MiB；缺失区间保留为未初始化区间。函数需要的字节缺失时明确失败。反编译不是原始源码，变量名和类型可能需要进一步分析；图和引用仅覆盖实际完成分析的代码。

会话、停止代次和上下文版本随结果一起校验。切换上下文后，过期的 F5/图/引用结果不会覆盖当前视图。只有同一模块内容和版本匹配时才复用反编译缓存。

## 快捷键与断点类型

| 操作 | 快捷键 |
| --- | --- |
| 切换所选指令的软件断点 | F2 |
| 运行到光标 | F4 |
| 反编译所选函数 | F5 |
| 单步进入 / 跨过 | F7 / F8 |
| 继续 / 暂停 | F9 / F12 |
| 运行到返回 | Ctrl+F9 |
| 跳转地址或符号 | Ctrl+G |

执行类操作需要真正可用的本机后端；Dump 下保持禁用。断点编辑器区分以下类型，不将 EPT 访问陷阱冒充软件断点：

- **软件执行断点**：INT3 / `#BP`，长度固定为 1；设计上与现有 EPT 执行影子组合，保留原始字节和已有 hook。
- **硬件执行断点**：DR0–DR3 执行比较，长度固定为 1。
- **硬件写入 / 读写断点**：长度 1、2、4、8 字节，地址必须自然对齐；x86 不支持独立的“只读”数据断点。
- 每个 CPU 只有四个物理 DR 地址槽，客户机已经使用的槽属于冲突资源，不是额外四个。页面显示槽位和安装状态，未安装不能显示为命中。

当前本机后端还不能进入可操作会话，因此上述本机执行命令不应被当作已可用于这台电脑的操作说明。

## “全停”有什么作用

OD 的普通进程暂停只暂停被调试进程；内核状态却会被其他 CPU、DPC、中断和线程继续修改。全停是让所有参与的客户机 CPU 在同一停止代次停下来，保存可恢复的 CPU 现场，提供一致的寄存器、内存和调用栈检查点，然后只释放所选 CPU 执行一条指令并重新停住。

同机全停时，Windows 调度器、Qt、ImGui 和 JVM 也一起暂停。此时不能依赖这些用户态窗口继续处理鼠标或 F5，必须由独立的 VMX-root 控制台负责显示、键盘和恢复；恢复后再同步回两个图形前端。JVM 不能在客户机停止时生成新的反编译结果：停机控制台只能使用预先准备的缓存，未缓存请求需等用户明确恢复后执行，不能为了 F5 悄悄恢复系统。

**当前仍缺少且未验收的部分**：独立 root 地址空间和异常路径、完整 XSTATE/事件恢复、多 CPU 真实停机屏障、当前 GTX 1060 扫描输出的接管/恢复、共享 Intel USB 控制器键盘接管/恢复、断点页真实发布，以及独立时钟下的故障恢复。这些以驱动 `MissingProofs` 反馈，不存在跳过检查的 ARM 入口。现有显示模式、驱动、USB 布线、BCD、VBS/Hyper-V 设置保持不变。

全停也不等于时间停止：DMA、SMM、GPU 和外部设备时钟仍可能运行。具体机制和驱动接点见 `Source/Debugger/Monitor/README.md`。

## 命令面与隔离

命令框只接受类型化检查命令：`u`、`db/dw/dd/dq`、`r`、`k`、`lm`、`ln`、`x` 和 `? 整数表达式`。不直接执行任意 DbgEng 命令，拒绝脚本、命令链、`.attach`、`.server`、`.shell` 等。

helper 采用本地命名管道、当前用户/SYSTEM ACL 和随机会话 token，拒绝网络管道客户端。普通操作在引擎所有者线程执行，取消分析走独立通道。地址和 64 位代次以字符串传输，避免 JSON 浮点精度丢失。通道损坏后不复用；强制终止 helper 不被解释成内核已恢复。

## 验证命令

```powershell
.\Tests\run_debug_monitor_tests.cmd
.\Tests\run_vt_debugger_tests.cmd
.\Tests\run_debuger_page_tests.cmd
.\Tests\run_debug_service_race_tests.cmd
.\Tests\run_language_tests.cmd
.\out\debugger-helper\KernelDebugServiceTests.exe .\Bin\Static .\out\debugger-fixtures\memory.dmp .\out\debugger-service-rewrite-test.json
.\out\debugger-helper\KernelDebugAnalysisTests.exe .\Bin\Static .\out\debugger-fixtures\memory.dmp .\out\debugger-analysis-dump-test.json
```

`KernelDebugAnalysisTests` 使用已有内核 Dump 中的实际 BOOTVID 模块，沿 service → helper → 私有 JVM → 原生反编译器验证 F5、映射、缓存、CFG、字符串和引用。独立 `KernelModuleAnalysisTests` 另用受控字节验证分支、缺页、取消和缓存异常。

驱动仅构建的命令为 `build_driver_full.cmd --build-only`。页面替身、离线 Dump、VT 分发 mock 和驱动编译验证分开记录；它们均不能代替本机断点命中、全停/单步/恢复与设备恢复测试。
