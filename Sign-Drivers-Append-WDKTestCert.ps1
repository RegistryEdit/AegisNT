param(
    [switch]$ForceAppend
)

$ErrorActionPreference = "Stop"

$signtool = "C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\signtool.exe"
$certThumbprint = "D6EBD29FE08683950FE6B83632317CB567FB4269"
$driverDir = Join-Path $PSScriptRoot "Bin\Drivers"
$drivers = @(
    (Join-Path $driverDir "Ring0Core.sys")
)

function Get-DriverSignatureThumbprints {
    param(
        [Parameter(Mandatory = $true)]
        [string]$DriverPath
    )

    $verifyOutput = & $signtool verify /v /all $DriverPath 2>&1
    $thumbprints = @()
    foreach ($line in $verifyOutput) {
        if ($line -match "SHA1 hash:\s*([0-9A-Fa-f]+)") {
            $thumbprints += $matches[1].ToUpperInvariant()
        }
    }

    return $thumbprints
}

function Test-DriverHasCertificateSignature {
    param(
        [Parameter(Mandatory = $true)]
        [string]$DriverPath,

        [Parameter(Mandatory = $true)]
        [string]$Thumbprint
    )

    $normalizedThumbprint = $Thumbprint.ToUpperInvariant()
    $thumbprints = Get-DriverSignatureThumbprints -DriverPath $DriverPath
    return $thumbprints -contains $normalizedThumbprint
}

if (-not (Test-Path -LiteralPath $signtool)) {
    throw "signtool not found: $signtool"
}

foreach ($driver in $drivers) {
    if (-not (Test-Path -LiteralPath $driver)) {
        throw "Driver not found: $driver"
    }
}

Write-Host "Using certificate thumbprint: $certThumbprint"
Write-Host "Appending signature for drivers in: $driverDir"

$driversToSign = @()
foreach ($driver in $drivers) {
    if (-not $ForceAppend -and
        (Test-DriverHasCertificateSignature -DriverPath $driver -Thumbprint $certThumbprint)) {
        Write-Host "Skipping already signed driver: $driver"
        continue
    }

    $driversToSign += $driver
}

if ($driversToSign.Count -eq 0) {
    Write-Host "All target drivers already contain the certificate signature."
} else {
    & $signtool sign /fd SHA256 /sha1 $certThumbprint /s My /as $driversToSign
    if ($LASTEXITCODE -ne 0) {
        throw "signtool sign failed with exit code $LASTEXITCODE"
    }
}

Write-Host ""
Write-Host "Post-sign signature summary:"
foreach ($driver in $drivers) {
    $thumbprints = Get-DriverSignatureThumbprints -DriverPath $driver
    $matchCount = @($thumbprints | Where-Object { $_ -eq $certThumbprint }).Count
    Write-Host ("{0}: WDKTestCert signatures = {1}" -f $driver, $matchCount)
}
