@echo off
setlocal
if not defined VCVARS64 set "VCVARS64=D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat"
if not defined QTDIR set "QTDIR=D:\Qt\6.7.3\msvc2022_64"
call "%VCVARS64%" >nul
if errorlevel 1 exit /b 1
set "PATH=%QTDIR%\bin;%PATH%"
set "OUT=%~dp0..\out\startup-responsiveness-tests"
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /std:c++20 /Zc:__cplusplus /EHsc /MD /utf-8 /DNOMINMAX ^
 /I"%QTDIR%\include" /I"%QTDIR%\include\QtCore" ^
 /Fo"%OUT%/" /Fe"%OUT%\StartupResponsivenessTests.exe" ^
 "%~dp0StartupResponsivenessTests.cpp" ^
 /link /LIBPATH:"%QTDIR%\lib" Qt6Core.lib
if errorlevel 1 exit /b 1
"%OUT%\StartupResponsivenessTests.exe"
exit /b %errorlevel%
