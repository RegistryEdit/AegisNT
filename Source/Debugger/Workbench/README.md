# Debugger：CE 工作台

默认 Debugger 页提供内存扫描、地址表、进程调试、指针与脚本。路由仍为 27，Qt 和 ImGui 共享会话。

页面、内存查看器、脚本、结构、指针、断点及高级分析弹窗使用 QFluent 控件或同源样式适配器。支持明暗主题、中英文切换。树视图、Qt 生成按钮使用 Fluent 适配器，文件选择走 FluentFileDialog。

## 工作流

1. 选择目标进程。以 PID、创建时间、架构和会话代次识别目标；生产内存后端固定为 Ring0Core，不会自动切到测试适配器。
2. 首次扫描 / 再次筛选支持 Byte、2/4/8 Bytes、Float、Double、UTF-8、UTF-16、带半字节通配符的 AOB；精确、范围、大小、未知初始值、变化、增减和指定差值。结果落盘，界面每页 500 行，支持撤销和取消。
3. 添加结果到地址表。可编辑描述、表达式、指针偏移、分组、快捷键，修改数值或冻结。冻结与补丁均回读验证，补丁恢复校验目标会话及当前字节。导入 CT 不会自动启用脚本或冻结。
4. 打开内存查看器。反汇编、Hex/ASCII、寄存器、原始栈、模块、断点、命中归并，带历史和书签。单条汇编、NOP、恢复上次补丁均使用相同内存后端。
5. 附加进程调试器后，F9 继续，F12 暂停，F7/F8 单步，F4 运行到光标，F2 添加断点，Ctrl+G 读取地址栏。地址表右键查找写入 / 访问会安装硬件日志断点；首次系统断点需 F9 继续。
6. 指针扫描可设置层数和最大偏移，模块内根保存为表达式，结果可保存、载入、再次筛选。显示偏移顺序为基址到末级。索引和路径数量设上限，耗时操作可取消。
7. 结构窗口支持推测基础字段、手动编辑名称 / 偏移 / 类型 / 大小、刷新、对比基址、跟随指针及 JSON 保存 / 载入。当前是平面字段编辑，完整数组与嵌套结构编辑尚未实现。
8. AA/Lua 编辑器可运行、禁用、保存到地址表并重新编辑。修改已启用脚本前须先禁用；清理失败会阻止切换目标并保留恢复状态。

## 兼容范围

AA 支持 `[ENABLE]` / `[DISABLE]`、alloc、label、define、assert、aobscan(module)、readmem、db/dw/dd/dq 和符号注册。启用按计划提交，失败回滚；禁用检查原补丁仍归本脚本所有。

Lua 5.3.6 提供常用 CE 内存读写、符号、AOB、autoAssemble、MemoryRecord、Timer、MemScan/FoundList API 子集。对象方法支持点号与冒号。`createThread` 在会话工作线程中使用协作式 coroutine，`sleep` 让出执行，并非并行 OS 线程。完整 CE 插件、GUI API、全部 CT/Lua 语义不在当前兼容范围。

Ctrl+F9 当前仅按栈顶返回地址执行到返回，不能用于任意函数序言和已调整栈现场。查看器栈是原始指针字，不等同于带符号标准调用栈。Dump 标准调用栈和 Ghidra F5 保留在“高级分析”；详见根目录 `DEBUGER.md` 的高级分析章节。

## 后端与验证

| 路径 | 状态 |
| --- | --- |
| Ring0Core 内存协议 | query/read/write/allocate/release/protect 已实现并通过驱动编译；创建时间绑定，单次传输上限 1 MiB。当前机器打开设备返回 Windows 577，尚未完成实际驱动读写验收。 |
| Windows 进程调试器 | 独立事件线程；真实 x64 / WOW64 受控进程已验证软件断点恢复重装、单步、硬件写入、新线程、日志命中、暂停继续和分离。暂停仅作用于目标进程。 |
| Windows 内存测试适配器 | 仅测试显式创建；真实进程扫描、读写、分配、恢复测试通过，不代表 Ring0Core 已验通。 |
| VT 进程访问观察 | 尚缺 process-scoped adapter，能力明确返回 false，硬件未验收。 |
| 内核全停调试 | 高级分析后端的独立研发能力；普通进程测试不能代替内核 VT 验收。 |

验证命令：

```powershell
.\Tests\run_workbench_tests.ps1
.\Tests\run_debuger_page_tests.cmd
.\Tests\run_language_tests.cmd
# 静态生产集成目标，禁止自动加载驱动和模块
C:\Users\admin\AegisNTStatic\app\glass-tests\AegisGlassIntegration.exe --memory-workbench .\out\workbench-production
# 只查询和读取，不加载或重载服务
.\out\workbench-tests\WorkbenchTests.exe --driver-probe
```

工作区位于应用目录 `Data/Debuger/workbench.json`。静态 EXE/DLL 链接同一核心，依赖许可证随包放入 `Debugger/third-party/workbench`。
