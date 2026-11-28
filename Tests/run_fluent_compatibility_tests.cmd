@echo off
setlocal
call "D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
set "QT=D:\Qt\6.7.3\msvc2022_64"
set "PATH=%QT%\bin;%PATH%"
set "OUT=%~dp0..\Bin\FluentCompatibilityTests"
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /std:c++20 /Zc:__cplusplus /EHsc /MD /utf-8 /DNOMINMAX /DQT_WIDGETS_LIB /DQT_GUI_LIB ^
  /I"%QT%\include" /I"%QT%\include\QtCore" /I"%QT%\include\QtGui" ^
  /I"%QT%\include\QtWidgets" /I"%QT%\include\QtTest" /I"%QT%\include\QFluent" ^
  /Fo"%OUT%\\" /Fe"%OUT%\FluentCompatibilityTests.exe" ^
  "%~dp0FluentCompatibilityTests.cpp" "%~dp0..\Source\UI\Common\Widgets\FluentFileDialog.cpp" ^
  "%~dp0..\Source\UI\Common\RuntimeLanguage.cpp" "%~dp0..\Source\AppContext.cpp" ^
  /link /LIBPATH:"%QT%\lib" Qt6Core.lib Qt6Gui.lib Qt6Widgets.lib Qt6Test.lib QFluent.lib
if errorlevel 1 exit /b 1
"%OUT%\FluentCompatibilityTests.exe" "%OUT%"
exit /b %errorlevel%
