@echo off
setlocal
if not defined VCVARS64 set "VCVARS64=D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat"
call "%VCVARS64%" >nul
if errorlevel 1 exit /b 1
set "OUT=%~dp0..\out\process-efficiency-tests"
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /std:c++20 /EHsc /W4 /utf-8 /DNOMINMAX /Fo"%OUT%/" ^
 /Fe"%OUT%\ProcessEfficiencyTests.exe" "%~dp0ProcessEfficiencyTests.cpp"
if errorlevel 1 exit /b 1
"%OUT%\ProcessEfficiencyTests.exe"
exit /b %errorlevel%
