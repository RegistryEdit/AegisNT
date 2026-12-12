@echo off
rem 构建用户态 ZZKEEP0000330000ZZ 程序，使其 ZZKEEP0000330001ZZ 与驱动保持一致。
setlocal
set VCTargetsPath=D:\Visual Studio\MSBuild\Microsoft\VC\v180\
call "D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
"D:\Visual Studio\MSBuild\Current\Bin\MSBuild.exe" "D:\C++\Tools\AegisNT\AegisNT.vcxproj" ^
  /p:Configuration=Release /p:Platform=x64 ^
  /m /v:minimal /nologo
exit /b %ERRORLEVEL%
