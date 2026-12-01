param(
    [string]$QtRoot = 'D:\Qt\6.7.3\msvc2022_64',
    [string]$QFluentSource = 'D:\QFluentKit',
    [string]$QWindowKitSource = 'D:\qwindowkit',
    [string]$Destination = (Join-Path $PSScriptRoot 'out\debug-deps\install'),
    [string]$CMake = 'D:\Visual Studio\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe',
    [string]$Generator = 'Visual Studio 18 2026'
)

$ErrorActionPreference = 'Stop'
function Invoke-CMake {
    & $CMake @args
    if ($LASTEXITCODE -ne 0) { throw "CMake failed with exit code $LASTEXITCODE" }
}

foreach ($required in @($CMake, "$QtRoot\lib\cmake\Qt6\Qt6Config.cmake",
        "$QFluentSource\CMakeLists.txt", "$QWindowKitSource\CMakeLists.txt")) {
    if (!(Test-Path -LiteralPath $required)) { throw "Missing build dependency: $required" }
}

$buildRoot = Join-Path $PSScriptRoot 'out\debug-deps'
$fluentBuild = Join-Path $buildRoot 'qfluent'
$windowBuild = Join-Path $buildRoot 'qwindowkit'

# 安装到本地目录，保留现有 Qt 安装及其 Release 库。
Invoke-CMake -S $QFluentSource -B $fluentBuild -G $Generator -A x64 `
    "-DCMAKE_PREFIX_PATH=$QtRoot" "-DCMAKE_INSTALL_PREFIX=$Destination" `
    '-DQFLUENT_INSTALL_TO_QT=OFF' '-DCMAKE_POLICY_VERSION_MINIMUM=3.5' `
    '-DCMAKE_CXX_FLAGS_DEBUG=/MDd /Zi /Od /Ob0 /RTC1 /MP8' `
    '-DCMAKE_SHARED_LINKER_FLAGS_DEBUG=/DEBUG /INCREMENTAL'
Invoke-CMake --build $fluentBuild --config Debug --target QFluent --parallel 8
Invoke-CMake --install (Join-Path $fluentBuild 'QFluent') --config Debug

Invoke-CMake -S $QWindowKitSource -B $windowBuild -G $Generator -A x64 `
    "-DCMAKE_PREFIX_PATH=$QtRoot" "-DCMAKE_INSTALL_PREFIX=$Destination" `
    '-DQWINDOWKIT_BUILD_EXAMPLES=OFF' '-DQWINDOWKIT_BUILD_TESTS=OFF' `
    '-DQWINDOWKIT_BUILD_QUICK=OFF' `
    '-DCMAKE_CXX_FLAGS_DEBUG=/MDd /Zi /Od /Ob0 /RTC1 /MP8' `
    '-DCMAKE_SHARED_LINKER_FLAGS_DEBUG=/DEBUG /INCREMENTAL'
Invoke-CMake --build $windowBuild --config Debug --parallel 8
Invoke-CMake --install $windowBuild --config Debug

foreach ($library in @('QFluentd', 'QWKCored', 'QWKWidgetsd')) {
    foreach ($file in @("lib\$library.lib", "bin\$library.dll")) {
        if (!(Test-Path -LiteralPath (Join-Path $Destination $file))) {
            throw "Debug dependency was not produced: $file"
        }
    }
}
Write-Host "Debug UI dependencies are ready in $Destination"
