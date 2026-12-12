# AegisNT 功能与界面修正

更新：2026-11-08。当前界面以用户最后确认的要求为准。

## 当前界面

- 新增操作选择采用 Task 页 Terminate 的 QFluent 布局：18 px 标题、11 px 说明、Operation 标签、360 px 下拉框、底部执行/取消。内容边距为 28/26/28/32。需要参数时才显示参数区，无参数时收起；保留必填校验、不可用模式禁用和防重复提交。
- Monitor 的 ETWMode / KernelMode 直接使用原有下拉框；进程监控方法、Disk 的模式选择和 Snapshot Lab 的采样间隔也恢复原有下拉框。
- 删除全页“扩展工具…”和“任务与历史”工具栏、Console/File 页的任务入口及全局任务历史窗口。删除 PageOperations 源文件和项目注册。
- 撤回对 20 处原有 QDialog 的批量转换，恢复独立窗口、尺寸、布局和关闭方式。覆盖 Task、Driver、File、Monitor、Network、Window、Snapshot Lab。修复防火墙原有表单的默认选项空白。
- Monitor 的 Event Archive 入口、录制/书签操作及后台归档采集已移除。原有监控、历史、规则和警报页面保留。
- 单次文件操作通过通知显示运行/完成状态、取消和结果详情。文件检查及模块清单显示本次结果。内存扫描在本页提供 Cancel；取消后保留上一轮候选。

## 保留的功能

| 入口 | 功能 |
| --- | --- |
| File / Delete… | Windows 删除、5 种驱动删除、同卷隔离、重启删除；递归和只读处理需手动勾选。只执行选定方法。 |
| File 右键菜单 | 文件身份、SHA-256、签名和属性、占用查询、手动选择句柄释放、隔离恢复。 |
| Memory / Scan / refine… | 首次扫描、匹配新模式、值改变、值未改变；上限 512 MiB / 1000 个候选。 |
| Memory / Rollback transaction… | 复核进程创建时间、读写方式和当前字节后恢复会话内写入记录；最多 128 条。 |
| Snapshot Lab | 服务/窗口/网络集合、旧快照导入、集合比较和基线检查、PID 复用校正。 |
| Module / Manifest / dependencies… | 可选清单、架构和依赖路径/摘要验证；旧模块继续使用原入口。 |
| Account / Chat | 请求和连接超时、状态处理及可选退避重连。 |

进程/线程/句柄采集、注册表备份恢复、服务配置、WFP 规则、磁盘范围导出、诊断等后端能力仍可通过 TUI 的 `ops` 命令调用；不再向 GUI 各页插入统一扩展入口。任务日志和 TUI 的 `tasks`、`task-cancel`、`task-export` 保留。

## 命名约定

主程序新增自定义类型、函数、变量、成员及常量使用 PascalCase。共享协议类型同步采用 `AegisFileRequest`、`AegisFileResult`、`AegisFileCapabilities` 等名称，IOCTL 数值、版本、字段布局不变。Qt/Windows/标准库接口及必须匹配的重写方法保留库规定名称；持久化 JSON 字段和命令标识保留原有协议键。

## 中文与用途命名

- 中英文资源键一致，共 3,394 条。包含按钮、提示、动态状态、文件操作、扫描、内核诊断和 Qt 标准文件对话框资源。内嵌翻译作为基础，外部 JSON 按条目覆盖。
- 动态模板保持参数顺序和路径内容；多行说明逐段翻译。语言切换保留最新状态，下拉框使用原始 ID 或原文执行操作。表格只在显示时翻译语义列，原始数据、名称和路径不变。
- 文件接口使用 `IoctlFileInspect`、`IoctlFileRemove`、`HandleFileOperation`；遥测和快照提示按用途命名。IOCTL 数值、结构布局和快照格式保持兼容。监控规则保存到 `Monitor/Rules`，兼容读取旧配置键。
- 新增主程序代码继续使用 PascalCase；Qt 必需的虚函数重写和系统接口保持原名。

## 构建与验证

独立主程序：`out/feature-expansion/app/AegisNT.exe`。未签名驱动：`out/feature-expansion/driver/Ring0Core.sys`。

```text
Tests\run_language_tests.cmd
Tests\run_operation_tests.cmd
Tests\build_feature_driver.cmd
python Tests\snapshot_roundtrip_tests.py
```

本轮结果：主程序与驱动编译通过；4,157 项语言断言、164 项操作断言、12 项快照断言及隔离配置中文启动检查通过。

操作回归包含文件、共享协议、内存筛选、模块清单、归档后端及 QFluent 选择框验证。从生产源文件提取 Terminate、Load Driver、Firewall 的实际布局进行 Qt 离屏渲染，不连接系统操作回调。检查独立窗口类型、按钮不裁切、默认选项和取消关闭。语言回归覆盖全部模板参数、动态刷新、语言往返切换、原始数据保留、下拉框校验和 Qt 文件对话框，中文截图为 `language-controls-zh.png`、`language-operation-zh.png` 和 `language-file-dialog-zh.png`。截图保存在 `Bin/OperationTests/`，验证清单及散列在 `out/feature-expansion/verification.json`。

本轮不加载驱动，也不在真实进程、服务或防火墙上执行更改。内核删除、服务/WFP 写入及回滚的 Windows 10/11 虚拟机验证仍未完成。文件路径与句柄存在身份检查后的竞争窗口；同步系统调用只在调用之间响应取消；内存回滚记录仅在当前会话有效。

## 数据位置

- `Data/Operations/`：任务 JSONL 日志；`Recovery/`：隔离/重启恢复记录。
- 隔离内容：原文件同卷的 `.aegis-quarantine`。
- `Data/Operations/Snapshots/`：各领域快照/报告；旧事件归档文件仍可保留。
- 模块清单：`<模块.dll>.manifest.json`，样例为 `Module/module.manifest.example.json`。

移除的页面工具栏不再创建页面采样定时器或自动归档任务。已有日志和恢复记录没有删除。
