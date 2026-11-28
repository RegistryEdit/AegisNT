@echo off
setlocal
if not defined VCVARS64 set "VCVARS64=D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat"
if not defined QTDIR set "QTDIR=D:\Qt\6.7.3\msvc2022_64"
call "%VCVARS64%" >nul
if errorlevel 1 exit /b 1
set "PATH=%QTDIR%\bin;%PATH%"
set "OUT=%~dp0..\out\liquid-glass"
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /std:c++20 /Zc:__cplusplus /EHsc /MD /utf-8 /W4 /O2 ^
 /I"%QTDIR%\include" /I"%QTDIR%\include\QtCore" ^
 /I"%QTDIR%\include\QtGui" /I"%QTDIR%\include\QtWidgets" /I"%QTDIR%\include\QtOpenGL" ^
 /Fo"%OUT%/" /Fe"%OUT%\LiquidGlassRenderTests.exe" ^
 "%~dp0LiquidGlassRenderTests.cpp" ^
 "%~dp0..\Source\UI\Common\Widgets\LiquidGlassRenderer.cpp" ^
 /link /LIBPATH:"%QTDIR%\lib" Qt6Core.lib Qt6Gui.lib Qt6Widgets.lib Qt6OpenGL.lib
if errorlevel 1 exit /b 1
for %%D in (Qt6Core Qt6Gui Qt6Widgets Qt6OpenGL) do copy /y "%QTDIR%\bin\%%D.dll" "%OUT%\" >nul
for %%D in (msvcp140 vcruntime140 vcruntime140_1 vcruntime140_threads) do copy /y "%VCToolsInstallDir%bin\Hostx64\x64\%%D.dll" "%OUT%\" >nul
if not exist "%OUT%\platforms" mkdir "%OUT%\platforms"
for %%P in (qwindows qoffscreen) do copy /y "%QTDIR%\plugins\platforms\%%P.dll" "%OUT%\platforms\" >nul
if not defined QT_QPA_PLATFORM set "QT_QPA_PLATFORM=windows"
if /i "%~1"=="themes" goto themes
if /i "%~1"=="benchmark" goto benchmark
set "QT_SCALE_FACTOR=1"
"%OUT%\LiquidGlassRenderTests.exe" "%OUT%\dpi100"
if errorlevel 1 exit /b 1
set "QT_SCALE_FACTOR=1.5"
"%OUT%\LiquidGlassRenderTests.exe" "%OUT%\dpi150"
exit /b %errorlevel%
:benchmark
set "QT_SCALE_FACTOR=1"
"%OUT%\LiquidGlassRenderTests.exe" "%OUT%\motion-%~2-dpi100.json" --benchmark
if errorlevel 1 exit /b 1
set "QT_SCALE_FACTOR=1.5"
"%OUT%\LiquidGlassRenderTests.exe" "%OUT%\motion-%~2-dpi150.json" --benchmark
exit /b %errorlevel%

:themes
set "QT_SCALE_FACTOR=1"
"%OUT%\LiquidGlassRenderTests.exe" --theme-shaders
if errorlevel 1 exit /b 1
set "QT_SCALE_FACTOR=1.5"
"%OUT%\LiquidGlassRenderTests.exe" --theme-shaders
if errorlevel 1 exit /b 1
set "QT_QPA_PLATFORM=offscreen"
"%OUT%\LiquidGlassRenderTests.exe" --theme-shaders --fallback
exit /b %errorlevel%
