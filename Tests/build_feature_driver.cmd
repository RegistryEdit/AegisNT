@echo off
setlocal
rem 仅构建入口。签名和部署仍为独立的项目操作。
pushd "%~dp0.."
if not defined AEGISNT_DRIVER_OUT set "AEGISNT_DRIVER_OUT=%CD%\out\feature-expansion\driver"
call build_driver_full.cmd --build-only
set "BUILD_RESULT=%errorlevel%"
popd
exit /b %BUILD_RESULT%
