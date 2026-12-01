@echo off
setlocal
if not defined VCVARS64 set "VCVARS64=D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat"
if not defined QTDIR set "QTDIR=D:\Qt\6.7.3\msvc2022_64"
call "%VCVARS64%" >nul
if errorlevel 1 exit /b 1
set "ROOT=%~dp0.."
set "OUT=%ROOT%\out\MemoryGui\Tests"
if not exist "%OUT%" mkdir "%OUT%"
pushd "%OUT%"
cl /nologo /c /std:c17 /utf-8 /MD /w "%ROOT%\External\Zydis\Zydis.c"
if errorlevel 1 exit /b 1
cl /nologo /std:c++20 /Zc:__cplusplus /EHsc /MD /utf-8 /DNOMINMAX ^
 /I"%ROOT%" /I"%QTDIR%\include" /I"%QTDIR%\include\QtCore" /I"%QTDIR%\include\QtGui" /I"%QTDIR%\include\QtWidgets" /I"%QTDIR%\include\QFluent" ^
 "%~dp0MemoryRangeTests.cpp" "%ROOT%\Source\Services\MemoryRange.cpp" "%ROOT%\Source\UI\Pages\MemoryRangeEditor.cpp" ^
 "%ROOT%\Source\UI\Common\RuntimeLanguage.cpp" "%ROOT%\Source\AppContext.cpp" "%ROOT%\Source\Core\Runtime\RuntimePaths.cpp" Zydis.obj ^
 /link /LIBPATH:"%QTDIR%\lib" Qt6Core.lib Qt6Gui.lib Qt6Widgets.lib QFluent.lib user32.lib
if errorlevel 1 exit /b 1
set "PATH=%QTDIR%\bin;%PATH%"
set "QT_QPA_PLATFORM=offscreen"
MemoryRangeTests.exe
set "RESULT=%errorlevel%"
popd
exit /b %RESULT%
