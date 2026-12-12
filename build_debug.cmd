@echo off
setlocal
pushd "%~dp0"
set "BUILD_PART=%~1"
if not defined BUILD_PART set "BUILD_PART=all"
if /i "%BUILD_PART%"=="deps" goto deps
if /i "%BUILD_PART%"=="driver" goto driver
if /i "%BUILD_PART%"=="app" goto app
if /i not "%BUILD_PART%"=="all" (
  echo Usage: build_debug.cmd [all^|app^|driver^|deps]
  set "BUILD_RESULT=2"
  goto finish
)
:app
if not exist "out\debug-deps\install\lib\QFluentd.lib" goto prepare
if not exist "out\debug-deps\install\lib\QWKCored.lib" goto prepare
if not exist "out\debug-deps\install\lib\QWKWidgetsd.lib" goto prepare
goto buildapp
:prepare
call :dependencies
if errorlevel 1 goto failed
:buildapp
if not exist "out\debug-build-fix" mkdir "out\debug-build-fix"
"D:\Visual Studio\MSBuild\Current\Bin\amd64\MSBuild.exe" AegisNT.vcxproj /p:Configuration=Debug /p:Platform=x64 /m /v:minimal /nologo /flp:"logfile=out\debug-build-fix\app-build.log;verbosity=normal;encoding=UTF-8"
if errorlevel 1 goto failed
if /i "%BUILD_PART%"=="app" goto succeeded
:driver
if not exist "out\debug-build-fix" mkdir "out\debug-build-fix"
rem ZZKEEP0000430000ZZ 28000 的包验证器提供 ZZKEEP0000430001ZZ/ZZKEEP0000430002ZZ DLL，不提供 ZZKEEP0000430003ZZ DLL。
rem 仅执行构建；驱动签名与加载仍交由现有部署流程处理。
"D:\Visual Studio\MSBuild\Current\Bin\amd64\MSBuild.exe" Drivers\Ring0Core\Ring0Core.vcxproj /p:Configuration=Debug /p:Platform=x64 /p:SignMode=Off /m /v:minimal /nologo /flp:"logfile=out\debug-build-fix\driver-build.log;verbosity=normal;encoding=UTF-8"
set "BUILD_RESULT=%ERRORLEVEL%"
goto finish
:deps
call :dependencies
set "BUILD_RESULT=%ERRORLEVEL%"
goto finish
:failed
set "BUILD_RESULT=1"
goto finish
:succeeded
set "BUILD_RESULT=0"
:finish
popd
exit /b %BUILD_RESULT%
:dependencies
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0build_debug_dependencies.ps1"
exit /b %ERRORLEVEL%
