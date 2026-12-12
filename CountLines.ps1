$ErrorActionPreference = 'Stop'

$Root = $PSScriptRoot
if (-not $Root) { $Root = (Get-Location).Path }

$ExcludeDirs = @('.git', '.vs', 'x64', 'Bin', 'Obj', 'node_modules', '.agents')
$ExcludePatterns = @('*.obj', '*.pdb', '*.lib', '*.exp', '*.ilk', '*.idb', '*.log', '*.tlog', '*.bin', '*.dat', '*.sys', '*.dll', '*.exe', '*.png', '*.jpg', '*.ico', '*.zip', '*.7z', '*.cache')

$Files = Get-ChildItem -LiteralPath $Root -Recurse -File -Force |
    Where-Object {
        $Rel = $_.FullName.Substring($Root.Length).TrimStart('\')
        $DirParts = $Rel -split '\\'
        $DirSkip = $false
        for ($i = 0; $i -lt $DirParts.Count - 1; $i++) {
            if ($ExcludeDirs -icontains $DirParts[$i]) { $DirSkip = $true; break }
        }
        if ($DirSkip) { return $false }
        foreach ($Pat in $ExcludePatterns) {
            if ($_.Name -like $Pat) { return $false }
        }
        return $true
    }

$TotalLines = 0L
$TotalFiles = 0

$ByExt = @{}

foreach ($F in $Files) {
    $Lines = 0
    try {
        $Reader = New-Object System.IO.StreamReader($F.FullName, [System.Text.Encoding]::UTF8, $true)
        try {
            while ($null -ne $Reader.ReadLine()) { $Lines++ }
        } finally {
            $Reader.Close()
        }
        $TotalLines += $Lines
        $TotalFiles++

        $Ext = $F.Extension.ToLower()
        if ([string]::IsNullOrEmpty($Ext)) { $Ext = '(noext)' }
        if (-not $ByExt.ContainsKey($Ext)) {
            $ByExt[$Ext] = [pscustomobject]@{ Ext = $Ext; Files = 0; Lines = 0L }
        }
        $ByExt[$Ext].Files++
        $ByExt[$Ext].Lines += $Lines
    } catch {
        Write-Warning "skip: $($F.FullName) - $($_.Exception.Message)"
    }
}

Write-Output ('Root: ' + $Root)
Write-Output ''
Write-Output ('{0,-12} {1,8} {2,12}' -f 'Extension', 'Files', 'Lines')
Write-Output ('-' * 34)
foreach ($Item in ($ByExt.Values | Sort-Object Lines -Descending)) {
    Write-Output ('{0,-12} {1,8} {2,12:N0}' -f $Item.Ext, $Item.Files, $Item.Lines)
}
Write-Output ('-' * 34)
Write-Output ('{0,-12} {1,8} {2,12:N0}' -f 'TOTAL', $TotalFiles, $TotalLines)
