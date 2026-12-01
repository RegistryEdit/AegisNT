@echo off
setlocal
if not defined VCVARS64 set "VCVARS64=D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat"
if not defined QTDIR set "QTDIR=D:\Qt\6.7.3\msvc2022_64"
call "%VCVARS64%" >nul
if not "%errorlevel%"=="0" exit /b 1
set "PATH=%QTDIR%\bin;%PATH%"
set "OUT=%~dp0..\out\gui-startup-integration"
for %%I in ("%OUT%") do set "OUT=%%~fI"
if not exist "%OUT%\fixtures" mkdir "%OUT%\fixtures"
if not exist "%OUT%\app" mkdir "%OUT%\app"
if not exist "%OUT%\obj" mkdir "%OUT%\obj"
cl /nologo /std:c++20 /EHsc /MD /utf-8 /W4 ^
 /Fo"%OUT%\obj\ModuleOutputCaptureTests.obj" /Fe"%OUT%\app\ModuleOutputCaptureTests.exe" ^
 "%~dp0ModuleOutputCaptureTests.cpp"
if not "%errorlevel%"=="0" exit /b 1
"%OUT%\app\ModuleOutputCaptureTests.exe"
if not "%errorlevel%"=="0" exit /b 1
cl /nologo /std:c++20 /EHsc /MD /utf-8 /LD ^
 /Fo"%OUT%\fixtures/" /Fe"%OUT%\fixtures\StartupSlowModule.dll" ^
 "%~dp0StartupSlowModule.cpp"
if not "%errorlevel%"=="0" exit /b 1
"D:\Visual Studio\MSBuild\Current\Bin\amd64\MSBuild.exe" "%~dp0..\AegisNT.vcxproj" ^
 /p:Configuration=Release /p:Platform=x64 /p:AegisStartupIntegration=true ^
 /p:OutDir="%OUT%\app/" /p:IntDir="%OUT%\obj/" /p:TargetName=GuiStartupIntegration ^
 /m /v:minimal /nologo /flp:"logfile=%OUT%\build.log;verbosity=normal;encoding=UTF-8"
if not "%errorlevel%"=="0" exit /b 1
for %%D in (Qt6Core Qt6Gui Qt6Widgets Qt6OpenGL Qt6Network Qt6Multimedia Qt6Svg Qt6Xml QFluent QWKCore QWKWidgets) do copy /y "%QTDIR%\bin\%%D.dll" "%OUT%\app\" >nul
for %%D in ("D:\OpenSSL-Win64\bin\libcrypto-*-x64.dll" "D:\OpenSSL-Win64\bin\libssl-*-x64.dll") do copy /y "%%~D" "%OUT%\app\" >nul
if not exist "%OUT%\app\platforms" mkdir "%OUT%\app\platforms"
copy /y "%QTDIR%\plugins\platforms\qwindows.dll" "%OUT%\app\platforms\" >nul
if not exist "%OUT%\app\Data" mkdir "%OUT%\app\Data"
copy /y "%~dp0..\Data\en_US.json" "%OUT%\app\Data\" >nul
copy /y "%~dp0..\Data\zh_CN.json" "%OUT%\app\Data\" >nul
"%OUT%\app\GuiStartupIntegration.exe" --dynamic-island "%OUT%"
if not "%errorlevel%"=="0" exit /b 1
"%OUT%\app\GuiStartupIntegration.exe" --imgui-workspace "%OUT%"
if not "%errorlevel%"=="0" exit /b 1
"%OUT%\app\GuiStartupIntegration.exe" "%OUT%\fixtures\StartupSlowModule.dll" "%OUT%\results-en_US.json" en_US
if not "%errorlevel%"=="0" exit /b 1
"%OUT%\app\GuiStartupIntegration.exe" "%OUT%\fixtures\StartupSlowModule.dll" "%OUT%\results-zh_CN.json" zh_CN
if not "%errorlevel%"=="0" exit /b 1
python "%~dp0runtime_cleanup_smoke.py"
if not "%errorlevel%"=="0" exit /b 1
python "%~dp0console_driver_startup_smoke.py"
if not "%errorlevel%"=="0" exit /b 1
python "%~dp0console_module_startup_smoke.py"
exit /b %errorlevel%
