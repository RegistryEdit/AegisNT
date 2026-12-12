# AegisNT Standard UI

独立的 Qt 设置界面，包含中英文搜索、运行时语言切换、明暗主题、玻璃材质和窗口透明度。`Ctrl+F` 聚焦搜索，`Esc` 清空。设置只在本次运行内生效。

这是界面组件示例，不是完整的 AegisNT 客户端。仅需本目录的源码，不依赖仓库其他目录或私有模块。

## Windows 构建与测试

使用 MSVC x64、CMake 3.24+、Ninja、Qt 6.7（Widgets、OpenGL）和匹配的 QFluent C++ 动态库。假设 Qt 与 QFluent 在同一安装前缀，包含 `include/QFluent/LineEdit.h`、`lib/QFluent.lib` 和 `bin/QFluent.dll`。在已启用 MSVC 的 PowerShell 中，从本目录运行：

```powershell
$env:Path = "$env:QTDIR\bin;$env:Path"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$env:QTDIR"
cmake --build build
ctest --test-dir build --output-on-failure
.\build\StandardUI.exe
```
