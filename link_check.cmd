@echo off
rem 仅执行链接验证：确认所有引用的内核符号都可解析，
rem 尤其是自行声明的 RtlRestoreContext 导入。
setlocal
set KIT=C:\Program Files (x86)\Windows Kits\10
set KM=%KIT%\Lib\10.0.28000.0\km\x64
set VCTargetsPath=D:\Visual Studio\MSBuild\Microsoft\VC\v180\
call "D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1

set LIB=%KM%;%KIT%\Lib\10.0.28000.0\um\x64;%LIB%

link.exe /nologo /DRIVER /SUBSYSTEM:NATIVE /INTEGRITYCHECK /OUT:"D:\C++\Tools\AegisNT\Drivers\Ring0Core\Bin\Check\Ring0Core_link_check.sys" ^
  /ENTRY:DriverEntry /MACHINE:X64 ^
  "D:\C++\Tools\AegisNT\Drivers\Ring0Core\Bin\Check\Driver.obj" ^
  ntoskrnl.lib hal.lib fltmgr.lib cng.lib fwpkclnt.lib BufferOverflowK.lib ^
  wdmsec.lib WppRecorder.lib ksecdd.lib
exit /b %ERRORLEVEL%
