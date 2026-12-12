# AegisNT

[中文](README.md) | [English](README_EN.md)

**面向 Windows x64 的系统管理、行为监控与内核分析工具。**

AegisNT 将进程、线程、内存、文件、注册表、窗口、网络和内核对象的检查与管理集中在一个桌面界面中。客户端使用 **C++20、Qt 6、QFluent 和 QWindowKit**，通过统一驱动 `Ring0Core.sys` 提供内核查询、保护规则与底层操作能力，并支持 DLL 功能模块扩展。

项目使用 `LicenseServer` 提供 HTTP 账户与更新服务和 TCP 聊天服务。**桌面端与驱动面向 Windows，服务端支持通过 CMake 在 Windows 和 Linux 上构建。**

## 功能

### 系统与进程管理

- **系统概览**：查看运行环境、驱动状态、CPU、内存、磁盘和网络等信息。
- **任务管理**：进程与线程枚举、搜索和刷新；支持终止、挂起、恢复、进程启动及创建阻止规则。
- **进程详情**：集中查看令牌、线程、句柄、模块、内存区域、`EPROCESS`、PEB 和缓解策略。
- **高级进程操作**：进程保护、PPL / 关键进程状态、令牌操作及 DLL 注入。
- **句柄操作**：在进程详情的 `Handles` 标签中查看对象类型与访问权限，支持强制关闭、复制和权限降级。
- **服务管理**：枚举服务与驱动服务，查看启动类型、运行状态、PID 和映像路径，执行启动、停止、重启与删除。

### 行为监控与网络管控

- **系统监控**：提供 ETW 与内核监控模式，采集进程、线程、映像、文件、注册表和网络等事件。
- **多视图监控**：包含 System、Process、Network、HTTP(S)、History、Rules、Devices 和 Alerts；支持事件过滤、详情查看及历史记录 CSV 导出。
- **监控规则**：管理文件、注册表与网络的审计 / 阻止规则，支持规则导入和导出。
- **HTTP(S) 检查**：查看请求、响应、头部与正文；HTTPS 检查依赖本地代理及检查证书。
- **连接表**：查看 IPv4 / IPv6 TCP、UDP 连接及关联进程。
- **WFP 防火墙规则**：按协议、远程地址、远程端口、方向和地址族添加阻止 / 放行规则，并支持删除与清空。

### 文件、注册表、窗口与热键

- **文件管理**：文件浏览、属性查看、删除 / 强制删除、文件保护及目录变更监控。
- **注册表管理**：浏览键和值，创建、修改、删除内容；提供启动项、映像劫持项视图和保护规则。
- **窗口管理**：枚举窗口、查看所属进程、调整窗口状态，并管理窗口保护列表。
- **全局热键**：枚举已注册热键，展示 PID、进程名、组合键、ID 与内核对象地址；支持搜索、自动刷新和移除选中热键。

### 驱动与内核分析

- **驱动检查**：枚举内核驱动、加载 / 卸载驱动，查看 DriverObject、IRP MajorFunction、Fast I/O 和设备链。
- **KernelInspector**：检查 MiniFilter、WFP、NDIS、安全状态、同步对象和会话，并提供内核调试、DSE 与 PatchGuard 控制入口。
- **系统表**：查看 IDT、GDT、SSDT、ShadowSSDT、I/O Timer、DPC、PiDDBCacheTable、CPU 寄存器、MSR 监视及 HAL 派发表。
- **回调检查**：查看内核回调及所属模块，管理支持的回调注册项。
- **内核研究**：符号解析、地址归属、完整性基线、Big Pool 汇总、对象命名空间、Rootkit 异常线索和内核模式扫描。
- **Hook 管理**：安装、启用、禁用、校验、移除和恢复受支持的钩子；当前实现覆盖 DriverDispatch、`FastIoCheckIfPossible`、SSDT、当前 CPU 的 IDT 和 x64 Inline。

符号服务使用 Microsoft 公共符号服务器，缓存位于程序目录下的 `Data/SymbolCache`。依赖内部结构或动态偏移的查询与操作，以当前系统上的解析结果和驱动返回状态为准。

### 内存、快照与磁盘

- **内存工具**：查看进程 / 内核内存、物理内存信息，执行可疑内存扫描，以及进程内存分配、释放和保护属性修改。
- **内存写入校验**：写入前读取原值，写入后读回比对；校验失败时尝试恢复原值，提供当前页面会话中最近一次成功写入的 `Rollback Last`。
- **写入审计**：成功校验的写入记录到 `Data/Audit/kernel-write-YYYYMMDD.jsonl`。该日志记录事务元数据，不是完整内存备份。
- **快照对比**：捕获进程、驱动和回调快照，保存 / 加载 JSON，进行 A/B 对比，展示新增、删除和修改项，并支持定时基线检查。
- **磁盘保护**：查看磁盘与分区信息，配置保护 / 仅审计模式，检查阻止事件，处理当前请求或一次性放行令牌，并读取保护范围或自定义范围内的扇区。

### 模块、账户与界面

- **模块管理与运行**：扫描 DLL 模块和驱动，加载 / 卸载、配置参数、执行模块、查看输出；模块类型包含 `Auxiliary`、`Exploit`、`Payload` 和 `Post`。
- **Payload 工具**：提供负载生成与远程会话相关入口；本地模块项目包含 ARP、HTTP/2 与 Payload 示例。
- **账户**：登录、注册、记住凭据、自动登录、修改密码及会员卡密兑换。桌面账号页不再提供账号中心或用户/卡密管理入口。
- **界面版本**：默认使用 Qt，ImGui（NL）界面和 Visual 功能仅限高级版；Qt 主题、语言及唤醒热键对普通版开放。
- **聊天**：连接 `LicenseServer` 的 TCP 聊天端口，查看在线用户并发送公共 / 私聊消息。
- **控制台**：汇总应用与模块输出，执行命令并查看结果。
- **个性化**：中英文切换、明暗主题、主题配色、Mica / Acrylic、壁纸、字体缩放、界面密度、透明度、托盘与全局唤起热键；设置页提供更新检查入口。

## 页面导航

当前注册并接入导航的页面共 **25 个**，分组如下：

| 导航位置 | 页面 |
| --- | --- |
| 顶层系统工具 | `Information`、`Task`、`Monitor`、`Registry`、`File`、`Window` |
| Kernel → Overview | `KernelInspector`、`KernelResearch`、`HotKeys` |
| Kernel → Execution | `Driver`、`ServiceManager`、`Network`、`Hook`、`Memory`、`Table`、`Callback` |
| Kernel → Storage | `Snapshot`、`Disk` |
| Module | `Payload`、`ModuleRun`、`ModuleManager` |
| 顶层辅助页面 | `Console`、`Chat`、`Account`、`Settings` |

页面定义见 [PageRegistry.cpp](Source/Pages/PageRegistry.cpp)，创建与导航分组见 [AegisNT.cpp](AegisNT.cpp)。`HandleLabPage` 源文件目前未接入独立导航，句柄管理的实际入口是 `Task` 的进程详情。

## 运行条件与组件

桌面端面向 **Windows 10 / 11 x64**，完整功能需要管理员权限。依赖内核内部结构的功能不保证在所有系统构建上可用。

| 组件 | 用途 | 使用条件 |
| --- | --- | --- |
| `AegisNT.exe` | 桌面客户端 | Qt、QFluent、QWindowKit、OpenSSL 等运行时依赖完整 |
| `Ring0Core.sys` | 内核查询、控制、监控与磁盘保护 | 与客户端协议匹配，并满足当前系统的驱动加载条件 |
| `LicenseServer` | 账户认证、用户管理、更新与 TCP 聊天 | **进入主窗口前需要可访问的服务端** |
| `MonitorHook.dll` | 目标进程监控 | 使用 Process 监控时需要 |
| WinDivert | 网络捕获和 HTTP(S) 检查 | 对应 DLL 可加载，驱动已安装并运行 |
| Npcap 及模块依赖 | 部分 ARP 等网络模块 | 按具体模块准备 |

`Ring0Core.sys` 是一个统一驱动，通过三个设备通道提供不同能力：

| 设备通道 | 职责 |
| --- | --- |
| `\\.\AegisCore` | 进程、线程、内存、窗口、服务、网络规则及内核检查 / 操作 |
| `\\.\AegisSentinel` | 内核事件、监控队列、过滤与审计 / 阻止规则 |
| `\\.\AegisDisk` | 磁盘保护、阻止事件与一次性放行 |

部分查询在驱动不可用时提供用户态回退；这不代表全部页面或操作都能在无驱动环境下运行。

## 首次运行

1. 准备客户端及运行时依赖；默认 Release 程序目录为 `Bin/`。
2. 启动合并服务端 `LicenseServer`，同时监听 HTTP `8888` 和聊天 TCP `1145` 端口。
3. 客户端使用编译时指定的服务地址。自部署时，修改 [ServerEndpoints.cpp](Source/Core/Configuration/ServerEndpoints.cpp) 中的登录、更新和聊天地址，再重新构建客户端。
4. 以管理员身份运行客户端，在登录对话框中登录，或点击 **Skip / 跳过** 进入访客模式。访客可使用本地工具，`Account` 与 `Chat` 需要登录；自动登录仍会重新认证。
5. 使用内核功能时，将匹配版本的 `Ring0Core.sys` 放入配置的驱动目录，检查驱动加载状态。默认配置启用模块与驱动自动加载。
6. 按需准备进程监控、网络捕获、HTTP(S) 或聊天组件。

```powershell
.\Bin\AegisNT.exe
```

### 独立终端（不是 GUI 的 Console 页）

```powershell
.\Bin\AegisNT.exe --console
.\Bin\AegisNT.exe --console --skip-login
```

`--console` 默认使用独立终端，避免 GUI 子系统程序启动后父级 cmd/PowerShell 继续读取键盘，导致登录菜单混入 `More?` 或输入丢失。需要复用 PowerShell 当前窗口时，显式使用 `Start-Process .\Bin\AegisNT.exe -ArgumentList '--console --reuse-console --skip-login' -NoNewWindow -Wait`；`-Wait` 必须保留。

- 登录选择页按 **Enter / S** 直接进入访客模式；无需先输入错误的账号密码。`--skip-login` 也会跳过自动登录，本次会话不读取已保存的登录状态作为认证结果。
- 已保存的自动登录改为菜单中的 **A** 显式触发；启动时先显示可输入的菜单，不让不可用的登录服务器挡住本地工具。
- `login` 随时登录，取消或再次跳过仍保留访客状态；`logout` 清理会话和保存的登录凭证。
- `pages` 浏览工具，`use Task` 或根提示符下输入 `2` 切换页面；支持英文名、当前语言名称和唯一匹配的简称。`back` 返回，`help` 查看当前页命令。
- 双行提示符：首行显示 `[HH:mm:ss] AegisNT > File > 访客 > 当前路径`，次行 `╰─ >` 专用于输入。青色突出品牌和页面，灰色显示时间与身份；窄窗口收紧间距，长路径省略中间部分，列表标题保留完整路径。每次新提示符更新本机时间。
- 新建的独立窗口使用 Windows 自带 Consolas；`--reuse-console` 保留宿主字体。背景和调色板沿用宿主；不需要安装字体或终端框架。
- 进入任意页面、切换视图或执行页面命令后自动显示数据，等待异步枚举完成再输出；`show` / `ls` / `list` / `dir` 在各页均可用，`refresh` 重新加载。加载超过 300 毫秒才显示提示，完成后报告耗时；等待上限仍为 10 秒。
- File 页支持 `dir` / `ls [路径]` / `list [路径]` 重新列目录、`cd "C:\目录"`、相对路径 `cd 子目录`、`cd ..`、`pwd`、`up`、`prev` / `forward` 历史导航。`back` 始终返回主提示符，跨页面请用 `use`。
- 活动表格默认每页 20 行：`show 2`、`next-page`、`prev-page` 翻页，`show all` 展示全部。分页读取最近快照，不重复枚举；刷新、筛选、进入页面或切换视图后回到第一页。File 的 `prev` 仍为目录历史。多表页只对活动表分页。
- `find "文本"` 查找当前页面完整快照；也支持 `ls | find "文本"`、`show | grep -n "文本"`、`help | findstr "文本"`。字面匹配、忽略大小写，支持中文和空格，显示命中行号、命中数及黄色关键字高亮。`show | find a | find b` 表示同时包含 a 和 b；引号中的 `|` 是普通文本。
- 表格管道搜索完整快照的所有可见行（包括其他分页），保留快照行号，可直接 `detail <行号>`；普通文本管道显示输出文本的逻辑行号。`find` 不改变筛选和分页，`filter "文本"` 才会筛选并重新编号。管道在程序内部处理，不调用系统 shell；来源支持 `show/ls/list/dir/pages/detail/help/search/pwd/version/whoami`。
- `help` 按导航、查看、会话、页面操作分组；`help all` 展示全部，`help <命令>` 优先展示当前页用法。与全局命令重名的页面操作使用 `run <命令>`，例如 Window 页的 `run show`。
- 输入时显示灰色补全预览，**Tab** 接受补全；多个候选会列出并支持继续 Tab 循环，管道后也能补全 `find/grep/findstr`。**↑/↓** 浏览本次会话的命令历史，**←/→、Home/End、Delete** 编辑，**Ctrl+U / Ctrl+W** 删除行前内容 / 上一个词，**Ctrl+L** 清屏并保留当前输入。
- **Esc / Ctrl+C** 取消当前输入或整个表单，密码显示为星号且不进入历史；`exit` 退出，空行 **Ctrl+D / Ctrl+Z** 也可退出。
- 表格按宿主实际显示列收缩；最小列宽仍放不下时使用逐条键值布局。目录用 `/` 与颜色区分；Settings 只显示分组表格。`filter` 清除筛选，`detail <行号>` 查看完整字段。公共文案跟随中英文设置，专业字段不批量翻译。
- `NO_COLOR` 或 `AEGISNT_NO_COLOR` 非空时关闭颜色，仍保留编号、计数和 `[Tab: 候选]` 提示；不支持 VT 的宿主使用 ASCII 布局。密码及表单不显示补全或进入命令历史。
- GUI 设置中打开的终端运行在独立子进程内，继承 GUI 当前会话。关闭终端不退出主窗口。

示例：

```text
use File
ls "D:\Logs" | find "error"
show | grep -n ".log" | find "2026"
detail 21
show 2
```

终端回归：`Tests\run_terminal_tests.cmd`；Release x64 编译后依次运行 `python -X utf8 Tests/terminal_smoke.py`、`python -X utf8 Tests/terminal_display_smoke.py`、`python -X utf8 Tests/terminal_modern_smoke.py`。覆盖真实目录与 Settings/ServiceManager/Network、独立输入与登录超时、分页、管道、补全、密码及中英文 40/80/120 列、无色和 ASCII 模式。最后一项把真实原生窗口截图和结果写入 `out/terminal-modern/`。测试使用 `out/terminal-regression/app/` 隔离配置和合成文件，不加载驱动或真实账号。

无参数 GUI 启动回归：`python -X utf8 Tests/gui_startup_smoke.py`，在隔离配置下确认不带 `--console` 的程序创建窗口并持续运行至少 5 秒。

启动响应回归：`Tests\run_startup_tests.cmd` 检查后台任务合并、事件循环响应和退出时序；`Tests\run_gui_startup_integration.cmd` 使用延迟初始化的测试插件，检查主窗口、模块页面和退出释放。启动模块扫描与首页磁盘、网卡采样在后台完成，页面只使用已发布的数据；隐藏页面暂停首页采样，局部布局变化只刷新相关控件的翻译。性能卡片先按当前语言生成文案再写入控件，相同文本不重复设置，避免中文界面刷新时短暂显示英文。

线程表按 2ms / 12 行分批更新并复用未变化单元格；监控规则清单仅在规则页可见时按 1 秒刷新，事件流保留原有 150ms 节拍。对应回归为 `Tests\run_thread_table_tests.cmd`、`python Tests/monitor_rules_refresh_tests.py`。

登录取消、控制台 `exit` / 登录菜单退出、父进程连接失败与正常退出共用清理流程：停止监控和子控制台，等待扫描、操作任务和页面后台线程，释放两套模块管理器的 DLL，再逆序卸载驱动服务。共享服务记录先回读状态，避免重复卸载；运行中的插件通过 `StopModule` 协作停止，未提供停止接口的插件需等待 `Run()` 返回。输出捕获在清理完成后关闭。

`Tests\run_gui_startup_integration.cmd` 同时执行 `Tests/runtime_cleanup_smoke.py`，覆盖真实 GUI/TUI 退出入口、运行与排队模块取消、IPC 失败/超时和重复清理，使用合成 DLL 及内存驱动桩。`Tests\run_background_worker_tests.cmd` 验证后台线程等待、捕获资源释放和关闭后拒绝新任务。

常见运行时目录如下；其中部分目录和文件按功能使用情况生成或部署：

```text
Bin/
├── AegisNT.exe
├── Data/
│   ├── Config.json
│   ├── SymbolCache/
│   └── Audit/
├── Drivers/
│   └── Ring0Core.sys
├── Modules/
├── ExtraDLL/
│   ├── MonitorHook.dll
│   └── WinDivert.dll
└── tls/
    └── qschannelbackend.dll
```

HTTPS 检查使用 `Data/CA_CERT.pem` 与 `Data/CA_KEY.pem`，并要求被检查客户端信任对应证书。配置与部署说明不意味着所有目标程序都能被解密检查。

## 从源码构建

### 桌面端与驱动

先核对工程中实际使用的工具链和路径：

| 项目 | 当前工程配置 |
| --- | --- |
| C++ | C++20，x64 |
| MSVC | `PlatformToolset=v145` |
| Qt | `6.7.3/msvc2022_64`，Core、Gui、Widgets、Network |
| Qt 构建集成 | Qt VS Tools / Qt MSBuild |
| UI 依赖 | QFluent、QWindowKit |
| 加密 / HTTP 检查 | OpenSSL x64 |
| 驱动 | WDK，`WindowsKernelModeDriver10.0`；目标 SDK 版本 `10.0.28000.0` |

这些是当前项目文件的配置值，并非所有可用版本的兼容性声明。更换工具链时，需要同步调整项目属性、Qt Kit、第三方库与驱动构建配置。

1. 安装相应 MSVC、Windows SDK / WDK、Qt 及第三方依赖。
2. 修改 [AegisNT.vcxproj](AegisNT.vcxproj) 中的本机路径，包括 Qt、Qt MSBuild、QFluent、QWindowKit 属性表及 OpenSSL 的包含 / 库目录和部署路径。工程目前包含 `D:\Qt\6.7.3\msvc2022_64`、`D:\OpenSSL-Win64` 等绝对路径。
3. 使用支持 `.slnx` 的 Visual Studio / MSBuild 打开 [AegisNT.slnx](AegisNT.slnx)，选择 `Release | x64`。
4. 按需构建 `AegisNT`、`Ring0Core`、`LicenseServer` 及模块项目。主程序输出到 `Bin/`，驱动工程的 Release x64 输出到 `Bin/Drivers/`。
5. 需要 Process 监控时，单独构建 `Platform/HookDLL/HookDLL.vcxproj`，将 `MonitorHook.dll` 部署到 `Bin/ExtraDLL/`；该工程未列入主解决方案。
6. 部署相应 Qt 插件和第三方运行库后，按“首次运行”配置账户服务并启动客户端。

完整解决方案的命令行构建入口：

```powershell
# 在已初始化对应 MSVC 环境的 Developer PowerShell 中执行
msbuild AegisNT.slnx /m /p:Configuration=Release /p:Platform=x64
```

完整解决方案还引用了服务端和独立模块；这些项目的源码与依赖也必须齐全。只构建桌面工程时，可在仓库根目录执行：

```powershell
msbuild AegisNT.vcxproj /m /p:Configuration=Release /p:Platform=x64 /p:OutDir=Bin\
```

> 当前 `.gitignore` 忽略了 `Drivers/`、`ModulesProject/`、`LicenseServer/`、`Tests/` 等目录。本地工作区存在这些源码，不代表从 Git 获取的副本也包含它们；构建前请确认所需文件齐全。根目录的 `build_ui.cmd`、`build_driver_full.cmd` 也包含开发机专用路径，需要按本机环境调整。

主程序与驱动的 `Debug | x64` 构建入口：

```powershell
.\build_debug.cmd          # 构建主程序和驱动
.\build_debug.cmd app      # 仅主程序
.\build_debug.cmd driver   # 仅驱动（不签名、不加载）
```

首次构建会从本机 `D:\QFluentKit` 和 `D:\qwindowkit` 编译 Debug UI 库，安装到 `out/debug-deps/install/`。可用 `build_debug_dependencies.ps1` 的 `-QFluentSource`、`-QWindowKitSource`、`-QtRoot`、`-CMake`、`-Generator` 参数调整源码及工具链路径；已有 Debug 库可通过 MSBuild 属性 `AegisDebugDependenciesDir` 指定安装目录。Visual Studio 构建前先执行一次 `.\build_debug.cmd deps`。

主程序输出为 `Bin/Debug/AegisNT.exe`，自动复制 Debug Qt 插件、QFluent、QWindowKit 和 OpenSSL 运行库；驱动输出为 `Bin/Debug/Drivers/Ring0Core.sys`，各自保留 PDB。构建日志位于 `out/debug-build-fix/`。脚本使用 64 位 MSBuild，以匹配 WDK 28000 的 INF 验证组件。驱动 Debug 保留 `/Od`、`DBG=1` 和编译警告，但与 Release 一样不将所有警告提升为错误。

### 合并服务端

根目录的 [CMakeLists.txt](CMakeLists.txt) **默认构建合并服务端 `LicenseServer`**，一个进程同时提供账户、更新与聊天服务，不构建 Qt 客户端或内核驱动。

要求 CMake 3.20+ 和 C++20 工具链。服务端还依赖 OpenSSL、SQLite3、libcurl、`cpp-httplib` 和 `nlohmann/json`；应先安装并确保 CMake 能找到它们。CPR 在未安装时下载固定版本源码。

```sh
cmake -S . -B build-server
cmake --build build-server --config Release --target LicenseServer
```

| 服务 | 默认监听 | 客户端地址来源 |
| --- | --- | --- |
| `LicenseServer` | `0.0.0.0:8888`，HTTP | `ServerEndpoints::LicenseAddress()` |
| `LicenseServer` 内的聊天服务 | `0.0.0.0:1145`，TCP | `ServerEndpoints::ChatHost()`、`ServerEndpoints::ChatPort()` |

可执行文件位置取决于 CMake 生成器，多配置生成器通常使用 `Release/` 子目录。`LicenseServer` 将 `LicenseServer.db` 保存在工作目录中；更新信息使用 `UpdateConfig.json`，CMake 会将其复制到构建目录。

Linux 发布包使用 `bash Tools/Linux/build.sh` 构建，输出 `out/linux-unified-release.tar.gz`。升级时先停止旧的两个服务，再运行合并版；保留原数据库与更新配置，客户端地址和端口无需改变。Ctrl+C / SIGTERM 同时关闭两个监听与聊天连接，任一端口不可用时启动失败。

Debian 10 / glibc 2.28 等旧系统使用 `out/linux-unified-static-release.tar.gz` 全静态包，无需系统 glibc 或附带 `.so` 库。使用 Alpine/musl 执行 `sh Tools/Linux/build-static.sh` 可重建；依赖和启动说明见 `Tools/Linux/STATIC-RELEASE-README.md`。升级时只替换可执行文件，并保持原启动工作目录，避免读到新建的空数据库。

## 配置与扩展

配置模板为 [Data/Config.json](Data/Config.json)，程序实际读写的是可执行文件旁的 `Data/Config.json`。初次构建只在目标配置不存在时复制模板，已有运行时配置不会被模板覆盖。

旧配置中的 `LicenseServer.Address`、`Chat.ServerIP` 和 `Chat.ServerPort` 不再生效。

| 配置节 | 主要内容 |
| --- | --- |
| `Application` | 语言、窗口尺寸、透明度等 |
| `Theme` | 明暗主题、配色、壁纸、材质、字体与密度 |
| `Drivers` | `Paths` 驱动目录、`AutoLoad` 自动加载 |
| `Modules` | `Paths` 模块目录、`AutoLoad` 自动加载 |
| `Chat` | 聊天偏好（如自动重连） |
| `Payload` / `PayloadShell` | 负载选项与会话连接配置 |

模块与驱动的相对路径按程序目录解析。模块扫描读取每个配置目录的直接子文件；使用额外子目录时，需要将其加入 `Paths`。

新增 DLL 模块时，参考 [ModuleBase.h](Module/ModuleBase.h) 与现有模块项目：

1. 继承 `ModuleBase`，实现 `Info()`、`Run()`，按需覆写 `Check()`。
2. 通过 `RegisterOption()` 注册参数，并导出 `CreateModule` / `DestroyModule`。
3. 对需要中止的长时间任务，按现有约定提供 `StopModule`。
4. 使用与主程序兼容的 x64 编译器、运行库及接口定义，将 DLL 和依赖部署到配置的模块目录。

[ModuleTemplate.cpp](ModuleTemplate.cpp) 是需要补全的结构草稿，不能直接作为可编译模块使用。

## 源码结构

```text
AegisNT.cpp                 主程序入口、页面装配与导航
AegisNT.vcxproj             Qt 桌面工程
AegisNT.slnx                桌面、驱动、服务端与模块解决方案
CMakeLists.txt              合并服务端跨平台构建
Source/
├── AppContext.*            应用共享状态
├── Auth/                   认证与凭据处理
├── Core/                   配置、主题、模块和会话运行时
├── Dialogs/                登录与注册
├── Pages/                  各功能页面
└── KernelResearch.h        符号服务与内核研究辅助
Platform/                   驱动通信、系统 API、注入与监控封装
Drivers/Ring0Core/           统一驱动与通信协议
Module/                     模块基类、参数及输出捕获
ModulesProject/             独立模块项目
LicenseServer/              HTTP 账户、更新与 TCP 聊天服务端
Data/                       默认配置、语言资源及检查证书相关文件
Installer/                  Inno Setup 安装脚本
Tests/                      专项测试与回归样例
External/                   第三方与辅助代码
Bin/                        桌面 Release 输出和运行时资源
```

桌面页面与多个运行时实现通过 `#include` 合入 `AegisNT.cpp`；驱动也通过 `Driver.cpp` 组织统一编译。修改项目文件时，应保留这一组织方式，避免重复编译已被包含的实现文件。

## 常见问题

| 现象 | 检查项 |
| --- | --- |
| 登录失败，无法进入主窗口 | 检查账户服务是否启动、编译时指定的服务地址与端口是否可达，以及账户是否有效 |
| Qt MSBuild 找不到或出现 `QMAKE_CXX.COMPILER_MACROS` / `QMAKE_MSC_VER` 错误 | Qt MSBuild 路径、MSVC 环境、Qt Kit 与工具链是否匹配 |
| 启动提示缺失 DLL 或 Qt 插件 | Qt、QFluent、QWindowKit、OpenSSL 和平台 / TLS 插件是否正确部署 |
| 内核查询失败或显示 unavailable | 管理员权限、驱动服务状态、驱动加载条件、系统版本及客户端 / 驱动协议是否匹配 |
| Process 监控无法启动 | `ExtraDLL/MonitorHook.dll` 是否存在，目标架构和注入方式是否适用 |
| Network / HTTP(S) 捕获失败 | WinDivert DLL、驱动状态和代理端口；HTTPS 还需检查证书配置；两种捕获模式不能同时启动 |
| 模块没有显示 | 配置目录、DLL 依赖、模块导出和 ABI 是否正确；扫描不递归子目录 |

## 实验性功能与使用边界

进程 / 句柄强制操作、内核写入、回调移除、Hook、磁盘保护以及 DSE / PatchGuard 控制可能影响系统稳定性。请仅在获得授权的设备上使用，并优先在可恢复的测试环境中验证。

KernelInspector 的 PatchGuard 分组提供 `DisablePatchGuard` 和 `TriggerPatchGuard` 两个操作。系统表可逐项移除符合驱动条件的 DPC 和 APC。**存在控制入口不等于在任意 Windows 构建上有效，也不保证避免蓝屏。** 内存回滚只覆盖当前页面保留的最近一次写入，不提供完整会话或跨重启恢复。

PG Chain 分组提供 `EnablePgChain`、`DisablePgChain` 与 `PgChainStatus`。`PgChainStatus` 会把生命周期、钩子位图、页跟踪、大池候选、上下文置信度、缺页计数与每个 hook 的解析/自证/安装结果逐项写入 Kernel Controls 表，每项占一行，状态栏只显示一句摘要；这些计数器彼此独立，不会被折叠成单一“已禁用”结论。

客户端与驱动的 IOCTL 和结构布局需要同步；升级时应配套更新。HTTPS 检查私钥、账户凭据与服务端签名配置应按部署环境独立管理，不要直接分发开发配置。

## 打包与许可

安装程序使用 `Installer/AegisNT.iss`，提供 VC++ Runtime、Npcap 和 HTTP 检查证书的可选安装。打包前需要调整 `SourceDir`、`DepDir`、依赖文件及证书信息。

当前仓库未提供项目级 `LICENSE` 文件；项目使用许可需由维护者明确，第三方组件遵循各自许可证。


### 静态 Release 构建

运行 `build_static.cmd`（PowerShell 下使用 `.\build_static.cmd`）可生成无需 Qt、QFluent、QWindowKit、OpenSSL 和 MSVC 运行库 DLL 的静态桌面客户端，输出到 `Bin/Static/AegisNT.exe`。构建步骤、验证及可选组件部署见 [静态构建说明](STATIC_BUILD.md)。

### DLL 形态（注入 explorer.exe）

同一套源码还会在静态构建中额外产出 `Bin/Static/AegisNT.dll`：自包含静态构建的共享库形态主程序，供外部注入器注入 explorer.exe（或任意 x64 宿主进程）运行，启动路径与 EXE 完全一致（登录 → 主窗口 → 事件循环）。

- **基目录规则**：一切配置/资源以 DLL 自身所在目录为基目录（`<DLL目录>\Data\Config.json` 等），与注入器路径、宿主进程路径无关；EXE 形态下该规则退化为 exe 目录。
- **启动时序**：`LoadLibrary` 加载后 DllMain 创建引导线程，等待 3 秒显式传参窗口；超时则读取可选的 `<DLL目录>\Data\StartupArgs.txt`（一行命令行，如 `--console --vmxon`）；仍无参数则启动默认 GUI。`--console` 在宿主内通过 `AllocConsole` 自建控制台。
- **注入登录**：`--auth-user b64:<用户名>` + `--auth-pass b64:<密码>`（base64 值规避转义）→ 跳过登录对话框，直接向 LicenseServer 发起真实 `/Login`（Token/UserType/Title 正常签发，Account/Chat 页随之可用）；`--auth-guest`（或用户名留空）→ guest 受限模式（本地工具可用，Account/Chat 页禁用）；**登录失败或服务器不可达 → 自动降级 guest**，控制台页给出原因且不弹窗不退出。注入凭据不持久化（不写 DPAPI 密码/自动登录标记）；`AegisNT.exe` 独立运行仍保留原登录对话框，Account 页登出后进入 guest 模式。
- **导出**：`AegisStartW(LPCWSTR)`（注入器第二阶段 `CreateRemoteThread` 传参，单指针签名）、`AegisMain(int, char*[])`（显式启动，幂等）、`AegisStop()`、`AegisIsRunning()`。`LoadLibraryW` 自动启动与显式调用有互斥保护，不会双开；与独立 EXE 共享同一单实例通道（已运行实例被唤起，后来者静默退出）。
- **崩溃兜底**：应用线程顶层 SEH 捕获后写 `<DLL目录>\Data\CrashDumps\*.dmp` + `crash.log` 并安静结束线程，宿主进程存活。覆盖应用线程的 SEH/C++ 异常；Qt 内部线程崩溃与 CRT fail-fast 仍会连带宿主（物理上限）。
- **权限差异**：explorer 为中完整性，驱动自动加载 / `--vmxon`（SCM 操作）会 ACCESS_DENIED，相关内核功能优雅降级并在控制台页记录错误；需要 SeDebugPrivilege 的操作对系统/受保护进程受限。
- **注入器约定**：`LoadLibraryW(绝对路径)` 与反射式注入均可（静态构建无外部 Qt DLL 依赖）；推荐流程为 `LoadLibraryW` → 解析目标内 `AegisStartW` 导出 → 写入参数字符串 → `CreateRemoteThread(AegisStartW)`。

`verify_static.ps1` 会校验 DLL 的导入表仅含系统 DLL 且导出齐全。
