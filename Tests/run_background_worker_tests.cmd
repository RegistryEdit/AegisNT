@echo off
setlocal
if not defined VCVARS64 set "VCVARS64=D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat"
call "%VCVARS64%" >nul
if errorlevel 1 exit /b 1
set "OUT=%~dp0..\out\background-worker-tests"
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /std:c++20 /EHsc /MD /utf-8 /Fo"%OUT%/" /Fe"%OUT%\BackgroundWorkersTests.exe" "%~dp0BackgroundWorkersTests.cpp"
if errorlevel 1 exit /b 1
"%OUT%\BackgroundWorkersTests.exe"
exit /b %errorlevel%
