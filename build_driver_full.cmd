@echo off
rem 直接编译并链接 ZZKEEP0000420000ZZ.sys（本机的 ZZKEEP0000420001ZZ ZZKEEP0000420002ZZ 集成
rem 无法解析 WDKContentRoot，因此工具集不会注入
rem 内核头文件路径）。使用上一次已确认成功构建的相同参数。
setlocal
set KIT=C:\Program Files (x86)\Windows Kits\10
set OUT=D:\C++\Tools\AegisNT\Drivers\Ring0Core\Bin\Out
if defined AEGISNT_DRIVER_OUT set "OUT=%AEGISNT_DRIVER_OUT%"
set VCTargetsPath=D:\Visual Studio\MSBuild\Microsoft\VC\v180\
call "D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1

set INCLUDE=%KIT%\Include\10.0.28000.0\km;%KIT%\Include\10.0.28000.0\km\crt;%KIT%\Include\10.0.28000.0\shared;%KIT%\Include\10.0.28000.0\ucrt;%KIT%\Include\10.0.28000.0\um;%INCLUDE%
set LIB=%KIT%\Lib\10.0.28000.0\km\x64;%KIT%\Lib\10.0.28000.0\um\x64;%LIB%

if not exist "%OUT%" mkdir "%OUT%"

cl.exe /c /nologo /Zi /W0 /WX- /diagnostics:column /sdl- /Ox /Os /Oy- ^
  /D _WIN64 /D _AMD64_ /D AMD64 /D _WIN32_WINNT=0x0A00 /D WINVER=0x0A00 /D WINNT=1 ^
  /D NTDDI_VERSION=0xA000012 /D _UNICODE /D UNICODE ^
  /GF /Gm- /Zp8 /GS /guard:cf /Gy /fp:precise /Zc:wchar_t- /Zc:forScope /Zc:inline /GR- ^
  /Fo"%OUT%\\" /Fd"%OUT%\Ring0Core.pdb" ^
  /external:W0 /Gz /wd4603 /wd4627 /wd4986 /wd4987 ^
  /FI"%KIT%\Include\10.0.28000.0\shared\warning.h" /FC /utf-8 ^
  /kernel -cbstring -d2epilogunwind /d1nodatetime /d1import_no_registry /d2Zi+ ^
  "D:\C++\Tools\AegisNT\Drivers\Ring0Core\Driver.cpp"
if errorlevel 1 exit /b 1

ml64.exe /c /nologo /Zi /Fo"%OUT%\VtAsm.obj" "D:\C++\Tools\AegisNT\Drivers\Ring0Core\Impl\AegisCore\Vt\VtAsm.asm"
if errorlevel 1 exit /b 1

link.exe /nologo /DEBUG:FULL /INCREMENTAL:NO /DRIVER /SUBSYSTEM:NATIVE /INTEGRITYCHECK /MACHINE:X64 ^
  /OUT:"%OUT%\Ring0Core.sys" /ENTRY:DriverEntry /PDB:"%OUT%\Ring0Core.pdb" ^
  "%OUT%\Driver.obj" "%OUT%\VtAsm.obj" ^
  ntoskrnl.lib hal.lib fltmgr.lib cng.lib fwpkclnt.lib BufferOverflowK.lib ^
  wdmsec.lib WppRecorder.lib ksecdd.lib
if errorlevel 1 exit /b 1

if /I "%~1"=="--build-only" (
  echo Ring0Core: compiled and linked; unsigned artifact retained, no deployment.
  exit /b 0
)

rem 对构建产物签名一次，再将完全相同的文件部署到两个路径。
rem 签名或复制失败必须导致构建失败，否则界面可能加载旧代码。
set DEPLOY=D:\C++\Tools\AegisNT\Bin\Drivers
set DEPLOY2=D:\C++\Tools\AegisNT\Bin\Drivers\Ring0Core

rem signtool 和证书均可用时，使用项目测试证书进行测试签名。
set CERT=D:\C++\Tools\AegisNT\Bin\Drivers\WDKTestCert_20260730_Abc123456.pfx
if not exist "%CERT%" (
  echo ERROR: Project test certificate is missing; signed deployment aborted.
  exit /b 1
)
signtool.exe sign /f "%CERT%" /p Abc123456 /fd sha256 "%OUT%\Ring0Core.sys"
if errorlevel 1 exit /b 1
if /I "%~1"=="--no-deploy" (
  echo Ring0Core: compiled, linked and signed; deployment skipped.
  exit /b 0
)
if not exist "%DEPLOY%" mkdir "%DEPLOY%"
if not exist "%DEPLOY2%" mkdir "%DEPLOY2%"
copy /Y "%OUT%\Ring0Core.sys" "%DEPLOY%\Ring0Core.sys" >nul
if errorlevel 1 exit /b 1
copy /Y "%OUT%\Ring0Core.sys" "%DEPLOY2%\Ring0Core.sys" >nul
if errorlevel 1 exit /b 1
copy /Y "%OUT%\Ring0Core.pdb" "%DEPLOY%\Ring0Core.pdb" >nul
if errorlevel 1 exit /b 1
copy /Y "%OUT%\Ring0Core.pdb" "%DEPLOY2%\Ring0Core.pdb" >nul
if errorlevel 1 exit /b 1
fc /b "%OUT%\Ring0Core.sys" "%DEPLOY%\Ring0Core.sys" >nul
if errorlevel 1 exit /b 1
fc /b "%OUT%\Ring0Core.sys" "%DEPLOY2%\Ring0Core.sys" >nul
if errorlevel 1 exit /b 1
fc /b "%OUT%\Ring0Core.pdb" "%DEPLOY%\Ring0Core.pdb" >nul
if errorlevel 1 exit /b 1
fc /b "%OUT%\Ring0Core.pdb" "%DEPLOY2%\Ring0Core.pdb" >nul
if errorlevel 1 exit /b 1
echo Ring0Core: compiled, linked, signed, and both deployment copies verified.
exit /b 0
