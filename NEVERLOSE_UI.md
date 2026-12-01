# AegisNT ImGui 工作区（Neverlose 风格参考）

## 运行

静态构建默认输出 `Bin/Static/AegisNT.exe`，同目录产出 `AegisNT.dll`；最新源码修改需要重新构建后生效。
发布配置和两套内嵌默认配置均设置 `Application.InterfaceRenderer` 为 `ImGui`。旧配置缺少该字段或字段无效时，加载配置会补写 `ImGui`。
**Qt 界面仅限已登录的高级版用户**。普通启动先在 ImGui 中完成登录；保存了 Qt 偏好的高级版账号会在登录验证后恢复 Qt。访客、普通版账号以及登录失败后的访客模式均使用 ImGui。
构建保留现有用户配置。

权限来自服务端确认后的内存会话（`IsLoggedIn && Premium`），不会从 JSON 中恢复高级版权限。界面选择控件、真正的渲染器切换入口和 Visual 功能运行时分别执行权限判断；退出账号或刷新为普通版时，Qt 停止接受操作并切回 ImGui。切换会先取消打开的模态弹窗和菜单，等待嵌套事件循环退出后再销毁 Qt 窗口，避免颜色或文件选择回调访问已释放控件；已保存的 Qt 选择偏好仍会保留。

**Visual 页的全部功能仅限高级版用户**，包括工作区强调色、侧栏/圆角、表格样式、动画，以及灵动岛、预览、位置和用量曲线。普通版使用 ImGui 内置默认外观，已保存的 Visual 设置不会生效；会员失效后立即关闭浮层和预览，保留偏好供恢复高级版后使用。主窗口与 Chat 的唤醒热键、语言和其他通用设置仍可使用。

## 界面与功能

- 按当前界面定制要求，左上角使用 **NEVERLOSE** 字标：`NEVER` 为白色，`LOSE` 使用当前强调色；字标随 180–260 px 侧栏宽度自动缩放。窗口产品名称仍为 AegisNT。参考 Neverlose 官网公开菜单示意的近黑侧栏、石墨灰内容区、细边框和紧凑控件；默认强调色为 `#00A8FF`。普通窗口使用真实的 16 px 圆角透明边缘和原生窗口区域，最大化/全屏时恢复方角。
- 常规设置与视觉选项使用标题置于边框外的双栏折叠卡片；窄窗口自动改为单栏，侧栏和内容分别滚动。
- 顶部 Save、页签及窗口按钮使用一致的高度和中心线；卡片按钮、开关、滑条数值及命中区域按同一行中心定位。页签超出宽度后进入 More 菜单，搜索可直接定位页面。
- 27 个原有页面路由均保留。业务页面由 `NlQtBridge` 渲染原 Qt 页面控件与数据模型；账号、聊天、常规设置和视觉页使用 ImGui 控件连接原有服务。
- Qt 控制器保留原信号、验证器、异步任务、模型排序/选择、右键菜单和操作回调；操作在 ImGui 帧外排队执行，支持 Qt 嵌套对话框事件循环。
- 支持树展开、表格多选、Ctrl+A/C、原委托编辑、嵌套子菜单、文件选择、输入验证、日期/时间控件、控制台命令与输出。
- Qt/ImGui 可往返切换；热键重新绑定到当前窗口。关闭工作区后进入系统托盘（系统托盘可用时），可恢复或退出。
- ImGui 完成启动登录、自动登录或 Skip 后，通过与 Qt 相同的运行时入口异步执行模块/驱动自动加载。直接进入已验证或访客工作区也会执行；切换渲染器复用正在进行的扫描，不重复构造模块。自动加载失败的驱动会记录名称和具体错误。
- **Settings → General** 提供主窗口及 Chat 的全局热键编辑、应用、清空和启用开关。这些通用设置不受 Qt/ImGui 主题显隐影响。应用会立即注册或重试；无效组合与冲突保留此前有效绑定，清空或关闭则注销。Details 中的热键编辑也支持输入后直接点击 Apply。
- 聊天使用原会话服务，支持 Enter 发送、Shift+Enter 换行、消息复制、会话选择、自动重连与断开。

### 表格、目录树与视觉调节

- 工具栏输入框使用剩余宽度，文字、按钮与输入框统一垂直对齐；窄窗口自动换行。
- 表格按提供的任务管理器参考图重绘：深灰表体、默认斑马纹、圆角深色固定表头，蓝色整行选中并带细描边；数字与地址列右对齐。长文字省略显示，悬停可查看全文；列仍可拖动调整宽度，宽表支持横向滚动。
- 进程名称位于最左侧，展示真实程序图标；没有映像路径时显示通用程序图标。路径到图标及 DirectX 纹理均缓存，绘制不重复读取图标文件。展示顺序与 Qt 表头一致，原模型逻辑列和操作数据保持一致。
- 文件目录树使用独立导航栏、轻量展开箭头、层级线与磁盘/文件夹图标；文件列表保留双击导航、选择和原右键操作。
- 右键菜单按提供的参考图使用紧凑深色面板、浅色线性图标、灰蓝悬停行与细分隔线；图标、文字、快捷键、勾选标记及子菜单箭头分列对齐，保留禁用项和嵌套菜单的原操作。
- Snapshot 改为上下分区：上方操作栏与基线监测、Snapshot A/B 选择和快照信息，下方分类页签与全宽比较结果。空状态说明下一步操作，不再将槽位选择、分类导航和结果并排画成三张表。
- **Visual → 表格外观**：紧凑/舒适/宽松三档行密度、交替行底色、行分隔线，以及本轮新增的表头、全文提示和悬停行高亮开关。
- **Visual → 界面动效**：页面内容淡入及 4 px 位移、侧栏与页签指示器滑动、开关滑动、卡片高度及箭头、输入焦点与菜单过渡；可关闭动效或调整时长（80–400 ms）。
- **Visual → 灵动岛位置/交互**：左/中/右对齐、顶部边距、不透明度、悬停展开、保持展开、独立动画开关，以及 CPU/内存历史曲线。历史按实际采样积累，最多显示最近 48 次采样。
- ImGui 视觉设置即时生效并保存；Qt Visual 页隐藏 12 项 ImGui 工作区专用外观设置，切换至 ImGui 后恢复并读取已保存值。两种渲染器均保留通用灵动岛设置，包括动画。灵动岛继续保持鼠标穿透，不抢焦点；关闭常驻时可临时预览 5 秒。

本轮新增 7 项保存在 `Visual.WorkspaceAppearance` 中的设置：

| 设置 | 配置键 | 范围/默认值 |
| --- | --- | --- |
| 强调色 | `Accent` | `0` 天蓝、`1` 紫罗兰、`2` 薄荷、`3` 琥珀；默认 `0` |
| 侧栏宽度 | `SidebarWidth` | 180–260 px；默认 220 px |
| 面板圆角 | `CardRadius` | 0–14 px；默认 10 px |
| 页面说明 | `ShowDescriptions` | 默认开启；同时控制页面副标题和设置说明 |
| 列表表头 | `TableHeaders` | 默认开启 |
| 悬停显示完整内容 | `CellTooltips` | 默认开启 |
| 悬停行高亮 | `RowHover` | 默认开启 |

已有配置缺少这些键时使用默认值；数值设置在读取和控件初始化时限制在上述范围内。Qt/ImGui 切换会重建目标界面，从当前配置回填控件。

参考来源：

- [Neverlose 官网](https://neverlose.cc/)
- [CS2 产品页](https://neverlose.cc/product?type=cs2)
- [官方菜单示意 SVG](https://neverlose.cc/static/assets/prod_assets/app-menu-rage.8c7c55318663.svg)

官网交互页面可能要求浏览器验证。本轮参考使用可访问的官方静态示意，工作区副本为 `out/ui-redesign/reference/neverlose-menu.svg`。

### 控件与账号卡片

- Qt 桥接与 ImGui 页面共享按钮、下拉框、开关、复选框、细轨滑条和输入焦点装饰；主按钮使用青蓝色，颜色设置按钮显示对应色块。
- 启动登录和账号登录使用居中卡片，登录/注册使用滑动指示器。登录页只收集用户名、密码和登录选项，登录请求不携带卡密。
- 卡密输入与兑换按钮位于登录后的 **Account → Membership**，和密码修改分栏。兑换使用当前账号的会话令牌，只有服务端确认会员状态后才显示兑换成功；Qt Account 与 ImGui Account 使用相同流程。
- 选择 **ImGui** 时，Settings 隐藏整组 Qt 主题选项，包括预设、背景、壁纸、颜色、字体/密度和主题预览；切回 **Qt** 时恢复显示。通用设置仍保留，ImGui 外观从 Visual 调整。
- 完整设置页卡片支持高度过渡，说明文字直接显示；展开立即恢复控件，收起立即停止隐藏控件的命中。
- 概览页共享真实采样：CPU 使用率、物理内存使用与提交量、Windows 所在卷的容量占用，以及网卡下载/上传速率。网络不再把字节速率映射为伪百分比；速率根据相同网卡计数差和实际采样间隔计算。首样本、查询失败、网卡变化或计数回退显示缺测状态，历史曲线按真实时间轴绘制，过期峰值不影响当前窗口刻度。
- 首页信息行、仪表标题、头像和应用图片保留各自图标；ImGui 暗色界面使用明确的图标颜色，避免继承 Qt 浅色主题后的黑色图标不可见。
- 动画活跃时按 16 ms 请求重绘，静止时回到 33 ms；关闭动效后直接显示最终状态。所有共享绘制原语尊重整体 Alpha。

## 主要代码

| 文件 | 作用 |
| --- | --- |
| `Source/UI/Common/Widgets/NlWorkspace.cpp/.h` | 工作区布局、导航、卡片、账号/聊天与窗口输入 |
| `Source/UI/Common/Widgets/NlDrawing.h` | 共享色板和绘制控件 |
| `Source/UI/Common/Widgets/NlQtBridge.cpp/.h` | Qt 控件/模型/对话框与 ImGui 的适配 |
| `Source/UI/Pages/SnapshotLabPage.cpp` | 快照操作、槽位页签与全宽比较结果布局 |
| `Source/UI/Pages/VisualPage.cpp` | Qt 中的 Visual 配置入口 |
| `Source/UI/Pages/SettingsPage.cpp` | Qt 主题选项按渲染器整组显隐 |
| `Source/Dialogs/LoginDialog.cpp`、`Source/UI/Pages/AccountPage.cpp` | 登录与账号内卡密兑换 |
| `AegisNT.cpp` | 原页面工厂、通知、热键和托盘接入 |
| `Data/en_US.json`、`Data/zh_CN.json` | 导航与功能文案 |
| `Tests/NeverloseIntegration.inc` | 通过真实窗口输入驱动的 ImGui 集成测试 |
| `Tests/WindowShapeRegression.inc`、`Tests/OverviewTelemetryRegression.inc`、`Tests/OverviewVisualRegression.inc` | 窗口透明圆角、原生区域、采样边界和首页实际绘制检查 |
| `Tests/GuiStartupIntegration.cpp` | 启动、账号、聊天、生命周期测试入口 |

## 构建与验证

```powershell
.\build_static.cmd -Stage app
.\verify_static.ps1
.\Tests\run_gui_startup_integration.cmd
.\Tests\run_language_tests.cmd
.\Tests\run_operation_tests.cmd
python Tests/membership_smoke.py Bin/Server/LicenseServer.exe --workspace-client out/gui-startup-integration/app/GuiStartupIntegration.exe
```

2026-12-01，圆角/图标/仪表改动已通过 501 项工作区交互检查、36 项灵动岛检查及 4637 项本地化断言，并完成一次静态构建与依赖验证。随后启动回归在 Chat 连接步骤失败：构建过程中端点源码及其测试配置发生更新，因此这次运行不计为整套启动检查通过。

随后新增的 ImGui 启动自动加载、热键设置和注册修复，以及默认 ImGui / Qt 与 Visual 高级版权限变更，均按用户要求只修改源码和配置，不再构建或运行测试。上述通过记录不代表这些后续改动已获得运行验证；现有 EXE 也不能代表本文件所述源码的最新状态。可自行使用上面的命令构建和验证。

本轮报告为 `out/ui-redesign/verification-report.md`，截图保存在 `out/ui-redesign/screenshots/`，包括真实进程列表、展开子菜单、760/1024/1600 px Snapshot、Visual 与登录后的 Account。`out/neverlose-rewrite/verification-report.md` 与 `out/neverlose-polish/verification-report.md` 是此前版本的历史记录。

验证区分真实 UI/文件/控制台/聊天操作与驱动级副作用：文件创建及重命名在临时目录执行；账号使用临时服务数据库；驱动加载、内核写入等使用原操作表单及测试后端验证，未逐项执行真实内核副作用。页面接入不改变原操作所需的权限、驱动和服务条件。
