param(
    [string]$OutputDir = (Join-Path $PSScriptRoot 'Bin\Static'),
    [string]$BuildDir = (Join-Path $env:USERPROFILE 'AegisNTStatic\app')
)
$ErrorActionPreference = 'Stop'
$buildRoot = Join-Path $PSScriptRoot 'out\static-build'
$exe = Join-Path $OutputDir 'AegisNT.exe'
$dll = Join-Path $OutputDir 'AegisNT.dll'
$probe = Join-Path $BuildDir 'probe\AegisStaticRuntimeProbe.exe'
$dumpbinCandidates = @(
    (Get-Command dumpbin.exe -ErrorAction SilentlyContinue).Source
) + @(Get-ChildItem -Path 'D:\Visual Studio\VC\Tools\MSVC\*\bin\Hostx64\x64\dumpbin.exe' -ErrorAction SilentlyContinue |
    Select-Object -ExpandProperty FullName)
$dumpbin = $dumpbinCandidates | Where-Object { $_ -and (Test-Path -LiteralPath $_) } |
    Select-Object -First 1
if (!$dumpbin) { throw 'dumpbin.exe not found. Run from a VS developer prompt or adjust the search path.' }
$reportRoot = Join-Path $buildRoot 'verification'
New-Item -ItemType Directory -Path $reportRoot -Force | Out-Null
$forbidden = '^(Qt[56].*|QFluent.*|QWK(Core|Widgets).*|lib(ssl|crypto).*|vcruntime.*|msvcp.*|ucrtbase)\.dll$'
$dependencies = @()
foreach ($binary in @($exe, $dll, $probe)) {
    if (!(Test-Path -LiteralPath $binary)) { throw "Missing build output: $binary" }
    $raw = & $dumpbin /dependents $binary
    if ($LASTEXITCODE -ne 0) { throw "dumpbin failed: $binary" }
    $raw | Set-Content -LiteralPath (Join-Path $reportRoot ((Split-Path $binary -Leaf) + '.imports.txt'))
    $imports = @($raw | ForEach-Object {
        if ($_ -match '^\s+([a-zA-Z0-9_.-]+\.dll)\s*$') { $Matches[1] }
    })
    $bad = @($imports | Where-Object { $_ -match $forbidden })
    if ($bad.Count) { throw "Unexpected dynamic imports in ${binary}: $($bad -join ', ')" }
    $dependencies += [pscustomobject]@{binary=$binary; imports=$imports}
}

# DLL form: verify the injection-contract exports are all present.
# Capture via .NET Process (native stdout capture inside a transcript
# session can intermittently come back empty).
$psi = New-Object Diagnostics.ProcessStartInfo
$psi.FileName = $dumpbin
$psi.Arguments = "/exports `"$dll`""
$psi.UseShellExecute = $false
$psi.RedirectStandardOutput = $true
$psi.RedirectStandardError = $true
$exportsProcess = [Diagnostics.Process]::Start($psi)
$exportsStdoutTask = $exportsProcess.StandardOutput.ReadToEndAsync()
$exportsStderrTask = $exportsProcess.StandardError.ReadToEndAsync()
if (!$exportsProcess.WaitForExit(30000)) {
    $exportsProcess.Kill()
    throw "dumpbin timed out: $dll"
}
$exportsRaw = @($exportsStdoutTask.Result) + @($exportsStderrTask.Result)
if ($exportsProcess.ExitCode -ne 0) { throw "dumpbin failed: $dll" }
if (-not ($exportsRaw | Where-Object { $_ })) { throw "dumpbin /exports produced no output: $dll" }
$exportsRaw | Set-Content -LiteralPath (Join-Path $reportRoot 'AegisNT.dll.exports.txt')
$requiredExports = @('AegisStartW', 'AegisMain', 'AegisStop', 'AegisIsRunning')
foreach ($name in $requiredExports) {
    if (!(($exportsRaw | Select-String -SimpleMatch $name) -and $true)) {
        throw "AegisNT.dll is missing the required export: $name"
    }
}

# Use a fresh probe-only directory, and remove Qt/dependency directories from PATH.
# The production executable requires elevation and is checked separately.
$runRoot = Join-Path $reportRoot ('probe-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $runRoot | Out-Null
$probeCopy = Join-Path $runRoot 'AegisStaticRuntimeProbe.exe'
Copy-Item -LiteralPath $probe -Destination $probeCopy
$start = New-Object Diagnostics.ProcessStartInfo
$start.FileName = $probeCopy
$start.WorkingDirectory = $runRoot
$start.UseShellExecute = $false
$start.CreateNoWindow = $true
$start.RedirectStandardOutput = $true
$start.RedirectStandardError = $true
$start.EnvironmentVariables['PATH'] = "$env:SystemRoot\System32;$env:SystemRoot"
$start.EnvironmentVariables['QT_PLUGIN_PATH'] = $runRoot
$start.EnvironmentVariables['QT_QPA_PLATFORM_PLUGIN_PATH'] = $runRoot
$start.EnvironmentVariables['QT_QPA_PLATFORM'] = 'windows'
$process = New-Object Diagnostics.Process
$process.StartInfo = $start
[void]$process.Start()
$stdoutTask = $process.StandardOutput.ReadToEndAsync()
$stderrTask = $process.StandardError.ReadToEndAsync()
if (!$process.WaitForExit(30000)) {
    $process.Kill()
    throw 'Static runtime probe timed out.'
}
$stdout = $stdoutTask.Result
$stderr = $stderrTask.Result
$stdout | Set-Content -LiteralPath "$reportRoot\runtime-probe.json"
$stderr | Set-Content -LiteralPath "$reportRoot\runtime-probe.stderr.txt"
if ($process.ExitCode -ne 0) { throw "Static runtime probe failed: $stdout $stderr" }
$runtime = $stdout | ConvertFrom-Json
if (!$runtime.passed) { throw 'Static runtime probe did not pass.' }
$result = [pscustomobject]@{
    passed=$true; executable=$exe; dll=$dll; sha256=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash;
    dllSha256=(Get-FileHash -LiteralPath $dll -Algorithm SHA256).Hash;
    size=(Get-Item -LiteralPath $exe).Length; dllSize=(Get-Item -LiteralPath $dll).Length;
    dependencies=$dependencies; runtime=$runtime;
    productionGuiStartup='Not checked by this script (requires elevation).'
}
$result | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath "$reportRoot\results.json" -Encoding UTF8
Write-Host "PASS: Qt/QFluent/QWindowKit/OpenSSL/MSVC runtime DLL imports are absent."
Write-Host "PASS: AegisNT.dll exports present: $($requiredExports -join ', ')."
Write-Host "PASS: native Windows window, QFluent resources, SVG and Schannel work from an EXE-only folder."
Write-Host "Report: $reportRoot\results.json"
