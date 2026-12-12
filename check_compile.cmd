@echo off
rem 直接对 Driver.cpp（合并翻译单元）进行仅编译验证，使用
rem 上一次成功构建的参数，并显式指定 WDK 头文件路径。
setlocal
set KIT=C:\Program Files (x86)\Windows Kits\10
set VCTargetsPath=D:\Visual Studio\MSBuild\Microsoft\VC\v180\
call "D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1

set INCLUDE=%KIT%\Include\10.0.28000.0\km;%KIT%\Include\10.0.28000.0\km\crt;%KIT%\Include\10.0.28000.0\shared;%KIT%\Include\10.0.28000.0\ucrt;%KIT%\Include\10.0.28000.0\um;%INCLUDE%

if not exist "D:\C++\Tools\AegisNT\Drivers\Ring0Core\Bin\Check" mkdir "D:\C++\Tools\AegisNT\Drivers\Ring0Core\Bin\Check"

cl.exe /c /nologo /W0 /WX- /diagnostics:column /sdl- /Ox /Os /Oy- ^
  /D _WIN64 /D _AMD64_ /D AMD64 /D _WIN32_WINNT=0x0A00 /D WINVER=0x0A00 /D WINNT=1 ^
  /D NTDDI_VERSION=0xA000012 /D _UNICODE /D UNICODE ^
  /GF /Gm- /Zp8 /GS /guard:cf /Gy /fp:precise /Zc:wchar_t- /Zc:forScope /Zc:inline /GR- ^
  /Fo"D:\C++\Tools\AegisNT\Drivers\Ring0Core\Bin\Check\\" ^
  /external:W0 /Gz /wd4603 /wd4627 /wd4986 /wd4987 ^
  /FI"%KIT%\Include\10.0.28000.0\shared\warning.h" /FC /utf-8 ^
  /kernel -cbstring -d2epilogunwind /d1nodatetime /d1import_no_registry /d2Zi+ ^
  "D:\C++\Tools\AegisNT\Drivers\Ring0Core\Driver.cpp"
exit /b %ERRORLEVEL%
