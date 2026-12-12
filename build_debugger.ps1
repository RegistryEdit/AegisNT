param(
    [string]$OutputDirectory = (Join-Path $PSScriptRoot 'Bin\Debug\Debugger'),
    [string]$QtRoot = (Join-Path $env:USERPROFILE 'AegisNTStatic\deps\qt'),
    [string]$SdkDebuggers = 'C:\Program Files (x86)\Windows Kits\10\Debuggers',
    [string]$DiaDll = 'D:\Visual Studio\DIA SDK\bin\amd64\msdia140.dll',
    [string]$VcVars = 'D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat',
    [string]$CMake = 'D:\Qt\Tools\CMake_64\bin\cmake.exe',
    [string]$Ninja = 'D:\Visual Studio\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe',
    [string]$AnalysisDependencies = (Join-Path $PSScriptRoot 'out\debugger-analysis-deps'),
    [switch]$SkipAnalysis,
    [int]$Jobs = 4
)
$ErrorActionPreference = 'Stop'
$outputPath = [IO.Path]::GetFullPath($OutputDirectory)
$buildPath = Join-Path $PSScriptRoot 'out\debugger-helper'
foreach ($tool in @($VcVars, $CMake, $Ninja, $DiaDll, (Join-Path $QtRoot 'lib\cmake\Qt6\Qt6Config.cmake'), (Join-Path $SdkDebuggers 'inc\dbgeng.h'))) {
    if (!(Test-Path -LiteralPath $tool)) { throw "Missing debugger build dependency: $tool" }
}
$environmentLines = & $env:ComSpec /d /c ('call "' + $VcVars + '" >nul && set')
if ($LASTEXITCODE -ne 0) { throw 'MSVC environment initialization failed.' }
foreach ($line in $environmentLines) {
    if ($line -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process') }
}
$env:VSLANG = '1033'
New-Item -ItemType Directory -Path $buildPath, $outputPath -Force | Out-Null
& $CMake -S (Join-Path $PSScriptRoot 'Tools\DebugHelper') -B $buildPath -G Ninja "-DCMAKE_MAKE_PROGRAM=$Ninja" '-DCMAKE_BUILD_TYPE=Release' "-DCMAKE_PREFIX_PATH=$QtRoot" "-DAEGIS_DEBUGGER_SDK=$SdkDebuggers" "-DAEGIS_DEBUGGER_OUTPUT_DIR=$outputPath"
if ($LASTEXITCODE -ne 0) { throw 'Debugger helper configure failed.' }
& $CMake --build $buildPath --parallel $Jobs
if ($LASTEXITCODE -ne 0) { throw 'Debugger helper build failed.' }
$runtimePath = Join-Path $outputPath 'runtime'
New-Item -ItemType Directory -Path $runtimePath -Force | Out-Null
$files = @('dbgeng.dll', 'dbghelp.dll', 'dbgcore.dll', 'dbgmodel.dll', 'symsrv.dll', 'srcsrv.dll')
$records = foreach ($name in $files) {
    $sourcePath = Join-Path $SdkDebuggers ('x64\' + $name)
    if (!(Test-Path -LiteralPath $sourcePath)) { throw "Missing SDK debugger runtime: $sourcePath" }
    Copy-Item -LiteralPath $sourcePath -Destination (Join-Path $runtimePath $name) -Force
    $version = (Get-Item -LiteralPath $sourcePath).VersionInfo.FileVersion
    [ordered]@{ name = $name; version = $version; sha256 = (Get-FileHash -LiteralPath $sourcePath -Algorithm SHA256).Hash; source = $sourcePath; redistribution = 'https://learn.microsoft.com/en-us/legal/windows-sdk/redist' }
}
Copy-Item -LiteralPath $DiaDll -Destination (Join-Path $runtimePath 'msdia140.dll') -Force
$records += [ordered]@{ name = 'msdia140.dll'; version = (Get-Item -LiteralPath $DiaDll).VersionInfo.FileVersion;
    sha256 = (Get-FileHash -LiteralPath $DiaDll -Algorithm SHA256).Hash; source = $DiaDll;
    redistribution = 'https://learn.microsoft.com/en-us/visualstudio/releases/2026/redistribution' }
$manifest = [ordered]@{
    schema = 1
    architecture = 'x64'
    source = 'Microsoft Windows SDK Debuggers'
    redistribution = 'https://learn.microsoft.com/en-us/legal/windows-sdk/redist'
    generatedUtc = [DateTime]::UtcNow.ToString('o')
    files = @($records)
    extensionsIncluded = $false
}
$utf8 = New-Object Text.UTF8Encoding($false)
[IO.File]::WriteAllText((Join-Path $runtimePath 'manifest.json'), ($manifest | ConvertTo-Json -Depth 8), $utf8)
if (!$SkipAnalysis) {
    & (Join-Path $PSScriptRoot 'Tools\DebugAnalysis\prepare.ps1') -DependencyDirectory $AnalysisDependencies -OutputDirectory (Join-Path $outputPath 'analysis')
    if ($LASTEXITCODE -ne 0) { throw 'Ghidra analysis runtime build/deployment failed.' }
}
$workbenchLicenses = Join-Path $outputPath 'third-party\workbench'
New-Item -ItemType Directory -Path $workbenchLicenses -Force | Out-Null
foreach ($entry in @(
    @('asmjit\LICENSE.md', 'AsmJit-LICENSE.md'),
    @('asmtk\LICENSE.md', 'AsmTK-LICENSE.md'),
    @('lua-5.3.6\doc\readme.html', 'Lua-README-and-LICENSE.html'),
    @('dependencies.json', 'dependencies.json'),
    @('THIRD_PARTY.md', 'THIRD_PARTY.md')
)) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot ('External\Workbench\' + $entry[0])) -Destination (Join-Path $workbenchLicenses $entry[1]) -Force
}
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'DEBUGER.md') -Destination (Join-Path $outputPath 'DEBUGER.md') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'Source\Debugger\Workbench\README.md') -Destination (Join-Path $outputPath 'WORKBENCH.md') -Force
Write-Host "Debugger helper, private runtime and workbench notices staged: $outputPath"
