param(
    [ValidateSet('all', 'deps', 'app', 'verify')][string]$Stage = 'all',
    [int]$Jobs = 6,
    [string]$WorkRoot = (Join-Path $env:USERPROFILE 'AegisNTStatic'),
    [string]$QFluentSource = 'D:\QFluentKit',
    [string]$QWindowKitSource = 'D:\qwindowkit',
    [string]$OpenSSLRoot = 'D:\OpenSSL-Win64',
    [string]$VcVars = 'D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat',
    [string]$CMake = 'D:\Qt\Tools\CMake_64\bin\cmake.exe',
    [string]$Ninja = 'D:\Visual Studio\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe'
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$projectRoot = $PSScriptRoot
$depsRoot = Join-Path $WorkRoot 'deps'
$qtRoot = Join-Path $depsRoot 'qt'
$hostRoot = Join-Path $depsRoot 'host'
$buildRoot = Join-Path $WorkRoot 'app'
$logRoot = Join-Path $projectRoot 'out\static-build'
$outputRoot = Join-Path $projectRoot 'Bin\Static'
if ($Jobs -lt 1) { throw 'Jobs must be positive.' }
foreach ($tool in @($VcVars, $CMake, $Ninja)) {
    if (!(Test-Path -LiteralPath $tool)) { throw "Missing build tool: $tool" }
}
New-Item -ItemType Directory -Path $buildRoot, $logRoot -Force | Out-Null
if ($WorkRoot -match '[+]') { throw 'Qt 6.7.3 requires a WorkRoot without + characters.' }

function Invoke-Native([string]$Tool, [string[]]$Arguments) {
    & $Tool @Arguments | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "$Tool failed with exit code $LASTEXITCODE" }
}

function Import-VcEnvironment {
    $command = 'call "' + $VcVars + '" >nul && set'
    $lines = & $env:ComSpec /d /c $command
    if ($LASTEXITCODE -ne 0) { throw 'MSVC x64 environment initialization failed.' }
    foreach ($line in $lines) {
        if ($line -match '^([^=]+)=(.*)$') {
            [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process')
        }
    }
    $env:Path = (Split-Path $CMake) + ';' + (Split-Path $Ninja) + ';' + $env:Path
    # Keep /showIncludes output and ZZKEEP0000340000ZZ's dependency prefix in one encoding.
    $env:VSLANG = '1033'
}

function Repair-NinjaIncludePrefix([string]$Directory) {
    # Older ZZKEEP0000350000ZZ versions can double-decode localized ZZKEEP0000350001ZZ /showIncludes.
    # Recover a valid ZZKEEP0000360000ZZ prefix so ZZKEEP0000360001ZZ tracks header dependencies.
    $rules = Join-Path $Directory 'CMakeFiles\rules.ninja'
    if (!(Test-Path -LiteralPath $rules)) { return }
    $rulesText = [IO.File]::ReadAllText($rules)
    $prefixMatch = [regex]::Match($rulesText, '(?m)^msvc_deps_prefix = ([^\r\n]*)')
    if (!$prefixMatch.Success) { return }
    $prefix = $prefixMatch.Groups[1].Value
    $strictUtf8 = New-Object Text.UTF8Encoding($false, $true)
    try { $recovered = $strictUtf8.GetString([Text.Encoding]::Default.GetBytes($prefix)) }
    catch { return }
    if ($recovered -eq $prefix) { return }
    $files = @($rules) + @(Get-ChildItem -Path "$Directory\CMakeFiles\*\CMakeC*Compiler.cmake" -File |
        ForEach-Object { $_.FullName })
    foreach ($file in $files) {
        $text = [IO.File]::ReadAllText($file)
        if ($text.Contains($prefix)) {
            [IO.File]::WriteAllText($file, $text.Replace($prefix, $recovered), $strictUtf8)
        }
    }
    $depsLog = Join-Path $Directory '.ninja_deps'
    if (Test-Path -LiteralPath $depsLog) {
        Move-Item -LiteralPath $depsLog -Destination ($depsLog + '.before-encoding-fix-' + [Guid]::NewGuid().ToString('N'))
    }
    Write-Host "Repaired Ninja's localized header dependency prefix: $Directory"
}

function Get-QtSource([string]$Module, [string]$ExpectedHash) {
    $downloadRoot = Join-Path $depsRoot 'downloads'
    $sourceRoot = Join-Path $depsRoot 'sources'
    New-Item -ItemType Directory -Path $downloadRoot, $sourceRoot -Force | Out-Null
    $name = "$Module-everywhere-src-6.7.3.zip"
    $archive = Join-Path $downloadRoot $name
    $cachedArchive = Join-Path $projectRoot "out\static-deps\downloads\$name"
    if (!(Test-Path -LiteralPath $archive) -and (Test-Path -LiteralPath $cachedArchive)) {
        Copy-Item -LiteralPath $cachedArchive -Destination $archive
    }
    if (!(Test-Path -LiteralPath $archive)) {
        $url = "https://download.qt.io/archive/qt/6.7/6.7.3/submodules/$name"
        Write-Host "Downloading $url"
        Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $archive
    }
    if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $ExpectedHash) {
        throw "Qt source checksum mismatch: $archive"
    }
    $source = Join-Path $sourceRoot "$Module-everywhere-src-6.7.3"
    if (!(Test-Path -LiteralPath "$source\CMakeLists.txt")) {
        Invoke-Native "$env:SystemRoot\System32\tar.exe" @('-xf', $archive, '-C', $sourceRoot)
    }
    return $source
}

function Build-Dependencies {
    $baseSource = Get-QtSource 'qtbase' '5333E674C59528DB436F97D67EF59869F0AA27E31BF4241734F835B3A4B6AD0A'
    $svgSource = Get-QtSource 'qtsvg' 'A3811488B7305A2494E406F075546D8F14388F464C0659848C946ABE77ACAF85'
    $baseBuild = Join-Path $depsRoot 'qtbase-build'
    New-Item -ItemType Directory -Path $baseBuild -Force | Out-Null
    if (!(Test-Path -LiteralPath "$baseBuild\build.ninja")) {
        Push-Location $baseBuild
        try {
            # ZZKEEP0000370000ZZ's Schannel backend is linked statically; it uses ZZKEEP0000370001ZZ ZZKEEP0000370002ZZ.
            # The application's direct ZZKEEP0000380000ZZ calls use the separate MT static libraries.
            Invoke-Native "$baseSource\configure.bat" @('-static', '-static-runtime',
                '-opensource', '-confirm-license', '-release', '-nomake', 'tests',
                '-nomake', 'examples', '-opengl', 'desktop', '-schannel', '-no-openssl',
                '-prefix', $qtRoot, '--', "-DCMAKE_MAKE_PROGRAM=$Ninja")
        } finally { Pop-Location }
    }
    Repair-NinjaIncludePrefix $baseBuild
    Invoke-Native $CMake @('--build', $baseBuild, '--parallel', "$Jobs")
    Invoke-Native $CMake @('--install', $baseBuild)

    $svgBuild = Join-Path $depsRoot 'qtsvg-build'
    Invoke-Native $CMake @('-S', $svgSource, '-B', $svgBuild, '-G', 'Ninja',
        "-DCMAKE_MAKE_PROGRAM=$Ninja", "-DCMAKE_PREFIX_PATH=$qtRoot",
        "-DCMAKE_INSTALL_PREFIX=$qtRoot", '-DCMAKE_BUILD_TYPE=Release',
        '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded', '-DQT_BUILD_TESTS=OFF',
        '-DQT_BUILD_EXAMPLES=OFF')
    Repair-NinjaIncludePrefix $svgBuild
    Invoke-Native $CMake @('--build', $svgBuild, '--parallel', "$Jobs")
    Invoke-Native $CMake @('--install', $svgBuild)

    # Keep qmsetup's generated host tools in this project's out directory.
    $hostBuild = Join-Path $depsRoot 'qmsetup-build'
    Invoke-Native $CMake @('-S', "$QWindowKitSource\qmsetup", '-B', $hostBuild,
        '-G', 'Ninja', "-DCMAKE_MAKE_PROGRAM=$Ninja", "-DCMAKE_INSTALL_PREFIX=$hostRoot",
        '-DCMAKE_BUILD_TYPE=Release', '-DQMSETUP_BUILD_TESTS=OFF',
        '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded')
    Repair-NinjaIncludePrefix $hostBuild
    Invoke-Native $CMake @('--build', $hostBuild, '--parallel', "$Jobs")
    Invoke-Native $CMake @('--install', $hostBuild)
}

function Build-Application {
    foreach ($required in @("$qtRoot\lib\cmake\Qt6\Qt6Config.cmake",
            "$qtRoot\lib\cmake\Qt6OpenGL\Qt6OpenGLConfig.cmake",
            "$hostRoot\lib\cmake\qmsetup\qmsetupConfig.cmake",
            "$QFluentSource\QFluent\src\FluentGlobal.h", "$QWindowKitSource\CMakeLists.txt",
            "$OpenSSLRoot\lib\VC\x64\MT\libcrypto_static.lib",
            "$OpenSSLRoot\lib\VC\x64\MT\libssl_static.lib")) {
        if (!(Test-Path -LiteralPath $required)) {
            throw "Missing static dependency: $required. Run build_static.cmd -Stage deps first."
        }
    }
    # Use the existing vcxproj as the authoritative source/moc/resource list.
    # Page .cpp files included by ZZKEEP0000410000ZZ.cpp must not be compiled a second time.
    [xml]$project = Get-Content -LiteralPath "$projectRoot\AegisNT.vcxproj" -Raw
    $namespaces = New-Object System.Xml.XmlNamespaceManager($project.NameTable)
    $namespaces.AddNamespace('msb', 'http://schemas.microsoft.com/developer/msbuild/2003')
    $paths = @($project.SelectNodes('/msb:Project/msb:ItemGroup/msb:ClCompile | /msb:Project/msb:ItemGroup/msb:QtMoc | /msb:Project/msb:ItemGroup/msb:QtRcc | /msb:Project/msb:ItemGroup/msb:ResourceCompile', $namespaces) |
        ForEach-Object { $_.GetAttribute('Include') } |
        Where-Object { $_ -and $_ -ne 'Tests\GuiStartupIntegration.cpp' -and $_ -notlike 'External\Workbench\*' } |
        Select-Object -Unique)
    $sourceLines = @('set(AEGISNT_CLIENT_SOURCES')
    foreach ($path in $paths) {
        $absolute = (Join-Path $projectRoot $path).Replace('\', '/')
        if (!(Test-Path -LiteralPath $absolute)) { throw "Missing client source: $absolute" }
        $sourceLines += ('  "' + $absolute + '"')
    }
    $sourceLines += ')'
    $sourceLines += 'set(AEGISNT_MOC_HEADERS'
    foreach ($node in $project.SelectNodes('/msb:Project/msb:ItemGroup/msb:QtMoc', $namespaces)) {
        $absolute = (Join-Path $projectRoot $node.GetAttribute('Include')).Replace('\', '/')
        $sourceLines += ('  "' + $absolute + '"')
    }
    $sourceLines += ')'
    $sourceFile = Join-Path $buildRoot 'ClientSources.cmake'
    [IO.File]::WriteAllLines($sourceFile, $sourceLines, (New-Object Text.UTF8Encoding($false)))
    Invoke-Native $CMake @('-S', "$projectRoot\cmake\StaticClient", '-B', $buildRoot,
        '-G', 'Ninja', "-DCMAKE_MAKE_PROGRAM=$Ninja", '-DCMAKE_BUILD_TYPE=Release',
        "-DCMAKE_PREFIX_PATH=$qtRoot;$hostRoot", "-DAEGISNT_QT_ROOT=$qtRoot",
        "-DAEGISNT_QFLUENT_SOURCE=$QFluentSource", "-DAEGISNT_QWINDOWKIT_SOURCE=$QWindowKitSource",
        "-DAEGISNT_OPENSSL_ROOT=$OpenSSLRoot", "-DAEGISNT_SOURCES_FILE=$sourceFile",
        "-DAEGISNT_OUTPUT_DIR=$outputRoot", '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded')
    Repair-NinjaIncludePrefix $buildRoot
    Invoke-Native $CMake @('--build', $buildRoot, '--parallel', "$Jobs")
    & "$projectRoot\build_debugger.ps1" -OutputDirectory (Join-Path $outputRoot 'Debugger') -QtRoot $qtRoot -VcVars $VcVars -CMake $CMake -Ninja $Ninja -Jobs $Jobs
    if ($LASTEXITCODE -ne 0) { throw 'Debugger helper build/deployment failed.' }
}

Import-VcEnvironment
Start-Transcript -Path "$logRoot\build.log" -Append | Out-Null
try {
    if ($Stage -in @('all', 'deps')) { Build-Dependencies }
    if ($Stage -in @('all', 'app')) { Build-Application }
    if ($Stage -in @('all', 'verify')) {
        & "$projectRoot\verify_static.ps1" -OutputDir $outputRoot -BuildDir $buildRoot
    }
    Write-Host "Static build stage '$Stage' completed. Output: $outputRoot"
} finally { Stop-Transcript | Out-Null }
