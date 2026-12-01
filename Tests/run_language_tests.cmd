@echo off
setlocal
call "D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
set "QTDIR=D:\Qt\6.7.3\msvc2022_64"
set "PATH=%QTDIR%\bin;%PATH%"
set "QT_QPA_PLATFORM=offscreen"
set "OUT=%~dp0..\Bin\OperationTests"
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /std:c++20 /Zc:__cplusplus /EHsc /MD /utf-8 /DNOMINMAX ^
 /I"%~dp0.." /I"%QTDIR%\include" /I"%QTDIR%\include\QtCore" /I"%QTDIR%\include\QtGui" /I"%QTDIR%\include\QtWidgets" /I"%QTDIR%\include\QtTest" /I"%QTDIR%\include\QFluent" ^
 /Fo"%OUT%/" /Fe"%OUT%\RuntimeLanguageTests.exe" ^
 "%~dp0RuntimeLanguageTests.cpp" "%~dp0..\Source\UI\Common\RuntimeLanguage.cpp" "%~dp0..\Source\UI\Common\Widgets\OperationModeDialog.cpp" ^
 "%~dp0..\Source\UI\Common\Widgets\FluentFileDialog.cpp" "%~dp0..\Source\Services\OperationTasks.cpp" "%~dp0..\Source\AppContext.cpp" "%~dp0..\Source\Core\Runtime\RuntimePaths.cpp" ^
 /link /LIBPATH:"%QTDIR%\lib" Qt6Core.lib Qt6Gui.lib Qt6Widgets.lib Qt6Test.lib QFluent.lib user32.lib
if errorlevel 1 exit /b 1
pushd "%~dp0.."
"%OUT%\RuntimeLanguageTests.exe"
set "RESULT=%errorlevel%"
popd
exit /b %RESULT%
