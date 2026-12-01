@echo off
setlocal
if not defined VCVARS64 set "VCVARS64=D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat"
if not defined QTDIR set "QTDIR=D:\Qt\6.7.3\msvc2022_64"
call "%VCVARS64%" >nul
if errorlevel 1 exit /b 1
set "PATH=%QTDIR%\bin;%PATH%"
set "QT_QPA_PLATFORM=offscreen"
set "OUT=%~dp0..\out\thread-render-tests"
python "%~dp0generate_thread_table_test.py" "%OUT%"
if errorlevel 1 exit /b 1
cl /nologo /std:c++20 /Zc:__cplusplus /EHsc /MD /utf-8 /DNOMINMAX ^
 /I"%QTDIR%\include" /I"%QTDIR%\include\QtCore" /I"%QTDIR%\include\QtGui" /I"%QTDIR%\include\QtWidgets" ^
 /Fo"%OUT%/" /Fe"%OUT%\fixture.exe" "%OUT%\fixture.cpp" ^
 /link /LIBPATH:"%QTDIR%\lib" Qt6Core.lib Qt6Gui.lib Qt6Widgets.lib
if errorlevel 1 exit /b 1
"%OUT%\fixture.exe"
exit /b %errorlevel%
