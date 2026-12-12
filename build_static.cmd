@echo off
setlocal
for /f "tokens=2 delims=:." %%C in ('chcp') do set "AEGIS_PREVIOUS_CODEPAGE=%%C"
chcp 65001 >nul
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0build_static.ps1" %*
set "AEGIS_BUILD_RESULT=%ERRORLEVEL%"
if defined AEGIS_PREVIOUS_CODEPAGE chcp %AEGIS_PREVIOUS_CODEPAGE% >nul
exit /b %AEGIS_BUILD_RESULT%
