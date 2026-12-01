# AegisNT 静态 Release 构建

客户端的静态构建入口是 `build_static.cmd`，使用现有 `AegisNT.vcxproj` 的
源文件、moc 和资源清单。原有 MSBuild Release/Debug 与服务端 CMake 配置保持不变。

```powershell
.\build_static.cmd
# 后续只重新构建客户端：
.\build_static.cmd -Stage app
# 只构建静态 Qt / qmsetup：
.\build_static.cmd -Stage deps
# 检查导入表、原生窗口、SVG、QFluent 资源与 TLS：
.\build_static.cmd -Stage verify
```

`AegisNTDll.vcxproj` 已并入 `AegisNT.slnx`：它是静态管线的 MSBuild 包装工程
（Makefile 工程，Build 命令即 `build_static.cmd -Stage app`），在 Visual Studio
里可直接构建/重构建 DLL，产物同样落在 `Bin/Static/`。静态链接清单仍以
CMake 管线为唯一权威，勿在 vcxproj 中复刻。

输出：`Bin/Static/AegisNT.exe` 与 `Bin/Static/AegisNT.dll`（DLL 形态主程序，
自包含，供注入器加载进 explorer.exe，契约见 [README](README.md) 的
「DLL 形态」小节）。日志：`out/static-build/build.log`。
验证报告：`out/static-build/verification/results.json`。
首次编译会下载并校验 QtBase/QtSvg 6.7.3 官方源码，并在项目的
`%USERPROFILE%/AegisNTStatic/deps/qt/` 安装静态 Qt。此后增量复用，首次构建耗时较长。
Qt 6.7.3 的源码构建脚本会把路径用于正则表达式，因此源码及中间目录放在
不含 `+` 的用户目录，避开项目路径 `D:/C++/` 中的 `++`；项目源码位置不变。

默认工具链是本机 `D:/Visual Studio` 的 MSVC x64 / Ninja 与 `D:/Qt/Tools/CMake_64` 的 CMake 3.30。
`build_static.ps1` 支持 `-VcVars`、`-CMake`、`-Ninja`、`-Jobs`、
`-WorkRoot`、`-QFluentSource`、`-QWindowKitSource` 与 `-OpenSSLRoot` 参数。

Qt、QFluent、QWindowKit、OpenSSL 与 MSVC 运行库采用静态链接 `/MT`。
QFluent 的静态导出头只在构建目录中的副本修补，外部源码目录保持原样；
QFluent 的图片/样式与应用翻译资源嵌入程序，Windows/SVG/Schannel 插件静态导入。
Qt HTTPS 使用 Windows Schannel，应用直接使用的 OpenSSL 调用链接 `MT/*_static.lib`。

`AegisNT.dll` 与 EXE 共用同一份源码清单与 moc 输出（`AegisNT.cpp` 被替换为
`Source/Core/Runtime/AegisDllEntry.cpp`，定义 `AEGIS_DLL_BUILD`），额外链接
`dbghelp.lib` 用于崩溃转储；DLL 无 UAC 清单。`verify_static.ps1 -Stage verify`
会校验 DLL 导入表仅含系统 DLL，且导出 `AegisStartW/AegisMain/AegisStop/AegisIsRunning`
齐全。

发布桌面程序时无需复制 Qt DLL 或 `platforms/qwindows.dll`。
`Data/Config.json` 仍是外置配置，重新构建时保留已有配置。
内核驱动、业务模块与 `MonitorHook.dll`、WinDivert 等可选组件仍按对应功能部署。
静态构建不会把这些可选组件打进 EXE，也不会改变它们的运行逻辑。

Qt 开源发布仍须满足所用 Qt 模块及第三方库的许可证要求。
回退到原构建方式，直接使用原来的 `build_ui.cmd` 或 Visual Studio 工程即可。
