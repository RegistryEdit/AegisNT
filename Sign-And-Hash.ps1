[CmdletBinding()]
param(
    [string]$File,
    [string]$Certificate = 'D:\C++\Cert\Self\MyCert.pfx',
    [string]$PasswordFile = 'D:\C++\Cert\Self\Key.txt',
    [string]$SignTool = 'C:\Program Files (x86)\Windows Kits\10\bin\10.0.28000.0\x64\signtool.exe'
)

$ErrorActionPreference = 'Stop'

# 将此文件粘贴到控制台/ISE 执行时，$PSScriptRoot 可能为空。
$BaseDir = if ([string]::IsNullOrWhiteSpace($PSScriptRoot)) {
    (Get-Location).Path
} else {
    $PSScriptRoot
}

if ([string]::IsNullOrWhiteSpace($File)) {
    $File = Join-Path $BaseDir 'Bin\AegisNT.exe'
}

if (-not [System.IO.Path]::IsPathRooted($File)) {
    $File = Join-Path $BaseDir $File
}

if (-not (Test-Path -LiteralPath $File -PathType Leaf)) { throw "File not found: $File" }
if (-not (Test-Path -LiteralPath $Certificate -PathType Leaf)) { throw "Certificate not found: $Certificate" }
if (-not (Test-Path -LiteralPath $PasswordFile -PathType Leaf)) { throw "Password file not found: $PasswordFile" }
if (-not (Test-Path -LiteralPath $SignTool -PathType Leaf)) { throw "signtool not found: $SignTool" }

# 有意将 Key.txt 作为完整密码文件读取，包括其现有格式。
$Password = Get-Content -LiteralPath $PasswordFile -Raw
& $SignTool sign /fd SHA256 /f $Certificate /p $Password $File
if ($LASTEXITCODE -ne 0) { throw "signtool failed with exit code $LASTEXITCODE" }

# 驱动固定校验签名者证书指纹（而非文件哈希），因此
# 二进制可自由重新构建和签名；只有更换证书时
# 才需要更新 ZZKEEP0001700000ZZ 中的 G_AllowedSignerCertSha256。自签名
# 根证书不在计算机信任存储中，因此有效签名会报告
# UnknownError 状态（“不受信任的根证书”）；证书仍然存在。
$Signature = Get-AuthenticodeSignature -LiteralPath $File
if ($Signature.SignerCertificate -eq $null) {
    throw "No Authenticode signer certificate found on $File"
}
$CertHash = $Signature.SignerCertificate.GetCertHashString('SHA256').ToUpperInvariant()
$CertBytes = for ($i = 0; $i -lt $CertHash.Length; $i += 2) { "0x$($CertHash.Substring($i, 2))" }
$CertLines = for ($i = 0; $i -lt $CertBytes.Count; $i += 8) {
    '    ' + (($CertBytes[$i..([Math]::Min($i + 7, $CertBytes.Count - 1))] -join ', ') + ',')
}

Write-Host "`nSigned: $File"
Write-Host "Signer certificate SHA-256: $CertHash"
Write-Host "`nC/C++ initializer (32 bytes) for G_AllowedSignerCertSha256:"
Write-Host "static const UCHAR G_AllowedSignerCertSha256[32] = {"
$CertLines | ForEach-Object { Write-Host $_ }
Write-Host "};"

& $SignTool verify /pa $File
if ($LASTEXITCODE -ne 0) { throw "Signature verification failed with exit code $LASTEXITCODE" }
