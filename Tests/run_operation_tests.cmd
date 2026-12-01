@echo off
setlocal
if not defined VCVARS64 set "VCVARS64=D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat"
if not defined QTDIR set "QTDIR=D:\Qt\6.7.3\msvc2022_64"
call "%VCVARS64%" >nul
if errorlevel 1 exit /b 1
set "PATH=%QTDIR%\bin;%PATH%"
set "QT_QPA_PLATFORM=offscreen"
set "OUT=%~dp0..\Bin\OperationTests"
if not exist "%OUT%" mkdir "%OUT%"
python "%~dp0prepare_dialog_fixtures.py"
if errorlevel 1 exit /b 1
cl /nologo /std:c++20 /Zc:__cplusplus /EHsc /MD /utf-8 /DNOMINMAX ^
 /I"%~dp0.." ^
 /I"%QTDIR%\include" /I"%QTDIR%\include\QtCore" /I"%QTDIR%\include\QtGui" /I"%QTDIR%\include\QtWidgets" /I"%QTDIR%\include\QtTest" /I"%QTDIR%\include\QFluent" /I"%QTDIR%\include\QtNetwork" ^
 /Fo"%OUT%/" /Fe"%OUT%\OperationRegressionTests.exe" ^
 "%~dp0..\Source\UI\Common\RuntimeLanguage.cpp" "%~dp0OperationRegressionTests.cpp" "%~dp0..\Source\Services\OperationTasks.cpp" ^
 "%~dp0..\Source\Services\FileOperationService.cpp" "%~dp0..\Source\UI\Common\Widgets\OperationModeDialog.cpp" "%~dp0..\Source\AppContext.cpp" "%~dp0..\Source\Core\Runtime\RuntimePaths.cpp" ^
 "%~dp0..\Source\Services\SystemOperations.cpp" "%~dp0..\Source\Services\SystemInspection.cpp" ^
 "%~dp0..\Source\Services\SystemServices.cpp" "%~dp0..\Source\Services\SystemRegistry.cpp" "%~dp0..\Source\Services\FirewallOperations.cpp" "%~dp0..\Source\Services\MemoryScan.cpp" ^
 /link /LIBPATH:"%QTDIR%\lib" Qt6Core.lib Qt6Gui.lib Qt6Widgets.lib Qt6Test.lib Qt6Network.lib QFluent.lib user32.lib
if errorlevel 1 exit /b 1
"%OUT%\OperationRegressionTests.exe"
exit /b %errorlevel%
